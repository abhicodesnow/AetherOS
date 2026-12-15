"""Check both QEMU's exit port and kernel output for every guest."""
import os
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
FAULTS = {
    "divide": "vector=0 #DE Divide error error=0x0000000000000000",
    "page": "vector=14 #PF Page fault error=0x0000000000000000 cr2=0x0000000000000000",
    "protection": "vector=13 #GP General protection error=0x000000000000fffc",
    "double": "vector=8 #DF Double fault error=0x0000000000000000",
}


def check_elf():
    """Check the linker contract independently of the firmware and bootloader."""
    elf = BUILD / "kernel.elf"
    headers = subprocess.check_output(["readelf", "-lW", elf], text=True)
    segments = [line.split() for line in headers.splitlines() if line.strip().startswith("LOAD ")]
    flags = ["".join(segment[6:-1]) for segment in segments]
    if flags != ["RW", "RE", "R", "RW"]:
        raise SystemExit(f"Unexpected ELF load permissions: {flags}")
    for segment in segments:
        address = int(segment[2], 16)
        if address < 0xffffffff80000000 or address % 4096:
            raise SystemExit(f"Unexpected kernel segment address: {address:#x}")
    if subprocess.check_output(["nm", "-u", elf]):
        raise SystemExit("Kernel has unresolved symbols")
    print("PASS higher-half ELF layout and permissions")


def boot(mode, bios=False):
    firmware = "BIOS" if bios else "UEFI64"
    label = f"{firmware}-{mode}"
    print(f"Booting {label}", flush=True)
    image = BUILD / f"aether-{mode}.iso"
    with (BUILD / "packaging.log").open("w") as log:
        subprocess.run(["sh", ROOT / "tools/iso.sh", "_deps/limine-src",
                        ROOT / "boot/limine.conf", "xorriso", mode],
                       cwd=BUILD, stdout=log, stderr=log, check=True)
    cmd = [sys.executable, ROOT / "tools/qemu.py", "--test", "--image", image]
    if bios:
        cmd.append("--bios")
    guest = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    output = guest.stdout.decode(errors="replace")
    fault = FAULTS.get(mode)
    expected = 0x11 if fault else 0x10
    # isa-debug-exit returns (value << 1) | 1. A reset or timeout must fail.
    valid = guest.returncode == (expected << 1 | 1)
    for marker in (f"[boot] {firmware} HHDM=0xffff", "[cpu] GDT TSS IDT=256",
                   "[acpi] MADT ioapics=", "[ready] bootstrap CPU online"):
        valid &= marker in output
    ticks = re.search(r"\[timer\] LAPIC ticks=(\d+)", output)
    valid &= bool(ticks and int(ticks[1]) >= 3)
    cpus = min(int(os.getenv("AETHER_CPUS", "2")), 8)
    valid &= f"[smp] CPUs online={cpus}" in output
    if mode in ("ipc", "ping"):
        rounds = 1000000 if mode == "ping" else 1024
        valid &= f"[ipc] bytes=64 rounds={rounds} cycles=" in output
        valid &= "[ipc] bytes=4096 rounds=1024 cycles=" in output
        valid &= "[user] checkpoint registers+stack restored" in output
        valid &= "[user] IPC grant, attenuation, revocation and shared ring ok" in output
        valid &= output.count("[isolated] user exception=14") == 3
        valid &= f"workers={cpus - 1}" in output
    if mode == "storage":
        restart = re.search(r"\[supervisor\] disk restarted us=(\d+)", output)
        valid &= bool(restart and int(restart[1]) < 100000)
        for marker in ("[driver] injecting disk fault", "[driver] VirtIO block online",
                       "[vfs] mounted /disk FAT32 and /ram RamFS",
                       "[wasm] missing import capability denied",
                       "Hello from WebAssembly on AetherOS!", "[services] disk, VFS, WASM passed"):
            valid &= marker in output
    if mode in ("memory", "bench"):
        valid &= "[mm] slab objects=100000 leaked_frames=0" in output
        valid &= "[mm] COW fault=1 rollback=ok leaked_frames=0" in output
    if fault:
        valid &= f"[fault] {fault}" in output and "[panic] unhandled interrupt" in output
        if mode == "double":
            valid &= "[cpu] IST1 active" in output
        frames = re.findall(r"\[frame\] (0x[0-9a-f]+)", output)
        valid &= len(frames) >= 3
        if frames:
            trace = subprocess.check_output(
                ["addr2line", "-Cfp", "-e", BUILD / "kernel.elf", *frames], text=True)
            output += trace
            valid &= "inject_fault" in trace and "kernel_main" in trace
            print(trace, end="")
    else:
        valid &= "[panic]" not in output and "[fault]" not in output
    (BUILD / f"{label}.log").write_text(output)
    if not valid:
        raise SystemExit(f"{label} failed (exit {guest.returncode})\n{output}")
    print(f"PASS {label}", flush=True)


if __name__ == "__main__":
    check_elf()
    boot("boot")
    boot("memory")
    boot("ipc")
    boot("storage")
    for test in FAULTS:
        boot(test)
    boot("boot", bios=True)
