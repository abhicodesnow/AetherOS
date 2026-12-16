"""Boot the ISO with disposable firmware state. Debugging listens on loopback only."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import threading
import intent

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--desktop", action="store_true")
    parser.add_argument("--workspace", action=argparse.BooleanOptionalAction, default=None,
                        help="attach the Linux workspace (default for graphical boots)")
    parser.add_argument("--workspace-disk", type=Path)
    parser.add_argument("--iso-only", action="store_true")
    parser.add_argument("--disposable", action="store_true")
    parser.add_argument("--disk", type=Path, help="use a separate persistent guest image")
    parser.add_argument("--monitor", type=Path)
    parser.add_argument("--debug", action="store_true")
    parser.add_argument("--bios", action="store_true")
    parser.add_argument("--image", type=Path, default=BUILD / "aether.iso")
    parser.add_argument("--test", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as temp:
        # Prefer hardware for interactive use. Keep automated timings on TCG.
        hardware = args.desktop and os.access("/dev/kvm", os.R_OK | os.W_OK)
        accel = os.getenv("AETHER_ACCEL", "kvm" if hardware else "tcg")
        cmd = ["qemu-system-x86_64", "-machine", "q35" if args.bios else "q35,sata=off", "-m", "256M",
               "-accel", accel, "-cpu", "host" if accel == "kvm" else "max", "-nic", "none",
               "-rtc", "base=localtime", "-smp", os.getenv("AETHER_CPUS", "2"),
               "-no-reboot",
               "-display", "gtk" if args.desktop else "none", "-serial", "stdio",
               "-monitor", f"unix:{args.monitor},server=on,wait=off" if args.monitor else "none"]
        if args.bios:
            cmd += ["-boot", "d", "-cdrom", str(args.image)]
        else:
            # Skip SATA port probing in OVMF. Keep the boot CD separate from
            # the legacy VirtIO block device that the guest owns after boot.
            cmd += ["-drive", f"if=none,id=dvd,format=raw,readonly=on,file={args.image}",
                    "-device", "virtio-scsi-pci,id=hba",
                    "-device", "scsi-cd,drive=dvd,bootindex=1"]
        workspace = None
        if not args.iso_only and (not args.test or "storage" in args.image.name):
            disk = args.disk or ROOT / "state" / "aether.img"
            if args.test or args.disposable:
                disk = Path(temp) / "test.img"
            disk.parent.mkdir(exist_ok=True)
            if not disk.exists():
                shutil.copyfile(BUILD / "seed.img", disk)
            cmd += ["-drive", f"if=none,id=storage,format=raw,file={disk}",
                    "-device", "virtio-blk-pci,drive=storage,disable-modern=on"]
        if not args.bios:
            firmware = Path(os.getenv("OVMF_DIR", "/usr/share/OVMF"))
            code = firmware / "OVMF_CODE_4M.fd"
            nvram = Path(temp) / "vars.fd"
            shutil.copyfile(firmware / "OVMF_VARS_4M.fd", nvram)
            cmd += ["-drive", f"if=pflash,format=raw,readonly=on,file={code}",
                    "-drive", f"if=pflash,format=raw,file={nvram}"]
        if args.debug:
            cmd += ["-S", "-gdb", "tcp:127.0.0.1:1234"]
        if args.test:
            cmd += ["-device", "isa-debug-exit,iobase=0xf4,iosize=0x04"]
        if not args.test and not args.iso_only:
            enabled = args.desktop if args.workspace is None else args.workspace
            if enabled:
                from workspace import Workspace
                target = args.workspace_disk or ROOT / "state" / "workspace.ext4"
                workspace = Workspace(Path(temp), Path(temp) / "temporary.ext4" if args.disposable else target)
            path = Path(temp) / "intent.sock"
            cmd += ["-device", "virtio-serial-pci,disable-modern=on,max_ports=1",
                    "-chardev", f"socket,path={path},server=on,wait=off,id=bridge",
                    "-device", "virtconsole,chardev=bridge"]
            threading.Thread(target=intent.serve, args=(path, os.getenv("AETHER_MODEL"), workspace),
                             daemon=True).start()
        try:
            return subprocess.run(cmd, timeout=120 if args.test else None).returncode
        except subprocess.TimeoutExpired:
            raise SystemExit("Timed out waiting for guest exit")
        except KeyboardInterrupt:
            return 0
        finally:
            if workspace:
                workspace.stop()


if __name__ == "__main__":
    raise SystemExit(main())
