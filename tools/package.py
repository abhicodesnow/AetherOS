"""Package a tested ISO together with its seed disk and QEMU runner."""
import hashlib
from pathlib import Path
import tarfile
import tempfile
import shutil

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
FILES = ["LICENSE", "README.md", "Makefile", "CMakeLists.txt",
         "build/aether.iso", "build/seed.img", "build/kernel.elf", "build/user.elf",
         "assets/SpaceGrotesk-OFL.txt", "assets/JetBrainsMono-OFL.txt"]
# Preserve relative documentation links while excluding developer state and caches.
for folder in ("boot", "docs", "include", "kernel", "servers", "tests", "tools", "userspace", "assets"):
    FILES.extend(str(path.relative_to(ROOT)) for path in sorted((ROOT / folder).rglob("*"))
                 if path.is_file() and path.suffix in {
                     ".md", ".svg", ".csv", ".gif", ".mp4", ".c", ".cpp", ".hpp", ".asm",
                     ".ld", ".py", ".sh", ".conf", ".ttf", ".png"})


def package():
    name = "AetherOS-x86_64"
    archive = BUILD / f"{name}.tar.gz"
    with tempfile.TemporaryDirectory(dir=BUILD) as folder:
        root = Path(folder) / name
        for item in FILES:
            dest = root / item
            dest.parent.mkdir(exist_ok=True, parents=True)
            shutil.copyfile(ROOT / item, dest)
        (root / "RUN.txt").write_text(
            "Run from the extracted directory with Python 3.10+, QEMU x86-64 and OVMF.\n\n"
            "Graphical console with GTK    python3 tools/qemu.py --desktop\n"
            "Headless serial console       python3 tools/qemu.py\n\n"
            "Press Ctrl+C to exit. See docs/desktop.md for the tour.\n"
            "The launcher attaches the seed disk and VirtIO console required for the full demo.\n")
        with (root / "SHA256SUMS").open("w") as sums:
            for item in FILES + ["RUN.txt"]:
                digest = hashlib.sha256((root / item).read_bytes()).hexdigest()
                sums.write(f"{digest}  {item}\n")
        with tarfile.open(archive, "w:gz") as out:
            out.add(root, arcname=name)
    print(archive)


if __name__ == "__main__":
    package()
