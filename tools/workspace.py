"""Start the networked Linux companion. No host drives, shell or shared directories."""
import base64
import binascii
import hashlib
import os
from pathlib import Path
import shutil
import socket
import subprocess
import threading
import tempfile
import time
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
STATE = ROOT / "state"
CACHE = STATE / "runtime"
BASE = "https://dl-cdn.alpinelinux.org/alpine/v3.23/releases/x86_64/"
NET = BASE + "netboot-3.23.8/"
WHEELS = "https://files.pythonhosted.org/packages/"
SOURCES = {
    BASE + "alpine-minirootfs-3.23.8-x86_64.tar.gz": "56e2810205c17a5dff78cdd7b2c2af4ccdef16f18d765d5bb0f527438b136676",
    NET + "initramfs-virt": "187258620253cac1400bf48cb6b8f8b70c4af59c6f8c637d0a27b5a4e899d369",
    NET + "vmlinuz-virt": "0c41150f2c75a1edf0456ffeb54880837fd9cba86cbf3a351c4a1c94b6ab7978",
    NET + "modloop-virt": "37cd6d77a271f8b99e0e019a5998ccc6c498687be017603de4db59304a4e520b",
    WHEELS + "59/d0/bb522283b90853afbf506cd5b71c650cf708829914efd0003d615cf426cd/pyte-0.8.2-py3-none-any.whl":
        "85db42a35798a5aafa96ac4d8da78b090b2c933248819157fc0e6f78876a0135",
    WHEELS + "fd/84/fd2ba7aafacbad3c4201d395674fc6348826569da3c0937e75505ead3528/wcwidth-0.2.13-py2.py3-none-any.whl":
        "3da69048e4540d84af32131829ff948f1e022c1c6bdb8d6102117aac784f6859",
}


def verified(url, digest, temp):
    path = CACHE / url.split("/")[-1]
    if not path.exists() or hashlib.sha256(path.read_bytes()).hexdigest() != digest:
        download = temp / path.name
        with urllib.request.urlopen(url, timeout=40) as src, download.open("wb") as dst:
            shutil.copyfileobj(src, dst)
        if hashlib.sha256(download.read_bytes()).hexdigest() != digest:
            raise ValueError(f"Checksum mismatch for {path.name}")
        shutil.copyfile(download, path)
    return path


def prepare(temp, disk):
    CACHE.mkdir(parents=True, exist_ok=True)
    root, init, kernel, modules, pyte, wcwidth = (
        verified(url, sha, temp) for url, sha in SOURCES.items())
    folder = temp / "overlay"
    folder.mkdir()
    shutil.copyfile(root, folder / "base.tar.gz")
    shutil.copyfile(pyte, folder / "pyte.zip")
    shutil.copyfile(wcwidth, folder / "wcwidth.zip")
    for path in (ROOT / "tools/guest").iterdir():
        if path.suffix in (".sh", ".py"):
            shutil.copyfile(path, folder / path.name)
    (folder / "init.sh").chmod(0o755)
    ramfs = temp / "initrd"
    shutil.copyfile(init, ramfs)
    with ramfs.open("ab") as output:
        names = "".join(p.name + "\n" for p in folder.iterdir())
        subprocess.run(["cpio", "--quiet", "-o", "-H", "newc", "--owner=0:0"], cwd=folder,
                       input=names.encode(), stdout=output, check=True)
    if not disk.exists():
        disk.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(dir=disk.parent) as new:
            new.truncate(6 * 1024**3)
            subprocess.run(["mkfs.ext4", "-q", "-F", new.name], check=True)
            # Never overwrite a disk created by a concurrent launch.
            os.link(new.name, disk)
    return kernel, ramfs, modules


class Workspace:
    def __init__(self, temp, disk):
        self.temp, self.disk = temp, disk
        self.process = self.channel = None
        self.status = "Starting Linux workspace"
        self.stopping = threading.Event()
        self.worker = threading.Thread(target=self.boot, daemon=True)
        self.worker.start()

    def boot(self):
        try:
            self.status = "Checking Linux runtime and disk"
            kernel, ramfs, modules = prepare(self.temp, self.disk)
            if self.stopping.is_set():
                return
            self.status = "Booting Linux workspace"
            path = self.temp / "workspace.sock"
            accel = "kvm" if os.access("/dev/kvm", os.R_OK | os.W_OK) else "tcg"
            log_dir = STATE if self.disk == STATE / "workspace.ext4" else self.temp
            with (log_dir / "workspace.log").open("wb") as log:
                self.process = subprocess.Popen([
                    "qemu-system-x86_64", "-m", "1536M", "-smp", "2", "-accel", accel,
                    "-cpu", "host" if accel == "kvm" else "max", "-kernel", kernel,
                    "-initrd", ramfs, "-append", "quiet console=ttyS0 rdinit=/init.sh panic=2",
                    "-no-reboot", "-display", "none", "-monitor", "none", "-serial", "stdio",
                    "-drive", f"file={self.disk},format=raw,if=virtio",
                    "-drive", f"file={modules},format=raw,if=virtio,readonly=on",
                    "-nic", "user,model=virtio-net-pci", "-device", "virtio-serial-pci",
                    "-chardev", f"socket,path={path},server=on,wait=off,id=workspace",
                    "-device", "virtserialport,chardev=workspace,name=workspace"],
                    stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
            channel = socket.socket(socket.AF_UNIX)
            while not self.stopping.is_set() and self.process.poll() is None:
                try:
                    channel.connect(str(path))
                    self.channel = channel
                    return
                except (FileNotFoundError, ConnectionRefusedError):
                    time.sleep(.05)
            channel.close()
            self.status = "Workspace stopped. Check state/workspace.log"
        except (OSError, ValueError, subprocess.CalledProcessError) as exc:
            self.status = "Setup failed. Check downloads, cpio and mkfs.ext4"
            print("Workspace setup failed", exc, flush=True)

    def relay(self, send):
        self.worker.join()
        if not self.channel:
            return
        try:
            with self.channel.makefile("rb") as stream:
                while line := stream.readline(3 * 1024**2):
                    if line.startswith(b"W") and line.endswith(b"\n"):
                        if line.startswith(b"WS") and len(line) < 256:
                            try:
                                self.status = base64.b64decode(line[2:-1], validate=True).decode("ascii")
                            except (binascii.Error, UnicodeError):
                                continue
                        send(line)
        except OSError:
            return
        self.status = "Workspace offline. See state/workspace.log"
        self.channel = None
        if not self.stopping.is_set():
            send(b"WD" + base64.b64encode(self.status.encode()) + b"\n")

    def request(self, message, send):
        channel = self.channel
        if message == b"ping\n" or not channel:
            send(b"WS" + base64.b64encode(self.status.encode()) + b"\n")
        if channel:
            try:
                channel.sendall(message)
            except OSError:
                send(b"WD\n")

    def stop(self):
        self.stopping.set()
        self.worker.join(timeout=2)
        if self.channel:
            try:
                self.channel.sendall(b"halt\n")
            except OSError:
                pass
        if self.process and self.process.poll() is None:
            try:
                self.process.wait(timeout=12)
            except subprocess.TimeoutExpired:
                self.process.terminate()
                self.process.wait(timeout=6)
