"""Opt-in end-to-end test. Both disks belong exclusively to this test."""
import base64
import subprocess
import tempfile
import time
from pathlib import Path

from session import Guest, region


def type_text(guest, value):
    names = {" ": "spc", ".": "dot", "/": "slash", "-": "minus", ":": "shift-semicolon",
             "+": "shift-equal", "=": "equal", "|": "shift-backslash", ">": "shift-dot",
             "&": "shift-7", "\n": "ret", ";": "semicolon"}
    guest.keys(" ".join("shift-" + c.lower() if c.isupper() else names.get(c, c) for c in value))


def wait_color(guest, name, rgb, timeout=90):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        pixels = region(guest.screen(name), 650, 294, 150, 120)
        if pixels == bytes.fromhex(rgb) * (150 * 120):
            return
        time.sleep(.5)
    raise AssertionError(f"Expected page color {rgb} in {name}")


def check(folder):
    disk = folder / "test.ext4"
    guest = Guest("--workspace", "--workspace-disk", str(disk), disk=folder / "aether.img",
                  log_name="workspace-test")
    try:
        guest.connect()
        print("Provisioning an isolated workspace from Alpine packages", flush=True)
        guest.wait("[workspace] ready", timeout=1200)
        guest.wait("[files] folder refreshed", guest.click(270, 101))
        guest.click(386, 217)
        offset = guest.log.stat().st_size
        type_text(guest, "test.txt\n")
        guest.wait("[files] folder refreshed", offset)
        guest.keys("down down ret")
        guest.wait("[files] editor opened")
        time.sleep(.7)
        type_text(guest, "hello aether")
        guest.keys("ctrl-o ret ctrl-x")
        guest.wait("[files] editor closed")
        guest.screen("workspace-files")
        guest.wait("[terminal] PTY connected", guest.click(166, 101))
        time.sleep(.8)
        type_text(guest, "cat test.txt | tr a-z A-Z > copy.txt\n"
                         "apk add Python3 && python3 --version > pyversion\n"
                         "sudo apt install -y tree && tree --version > installed\n"
                         "snap install jq && jq --version > jqversion\n")
        print("Testing Bash pipelines, Python aliases and Alpine installs via apt and snap", flush=True)
        time.sleep(10)
        guest.screen("workspace-terminal")
        # Use a deterministic site served from the companion itself. The
        # JavaScript click must change the pixels seen in AetherOS.
        html = b"""<body bgcolor="#2166ad" onclick="this.style.background='#15aa66'"><a style="display:block;height:100vh" href="test.txt" download>Aether</a></body>"""
        data = base64.b64encode(html).decode()
        type_text(guest, f"echo {data} | base64 -d > index.html\npython3 -m http.server 8000 -b 127.0.0.1\n")
        offset = guest.log.stat().st_size
        guest.keys("meta_l-2")
        guest.wait("[desk] 2", offset, timeout=20)
        guest.wait("[open] Browser", guest.click(270, 205))
        type_text(guest, "http://127.0.0.1:8000/\n")
        wait_color(guest, "workspace-web", "2166ad")
        guest.click(490, 316)
        wait_color(guest, "workspace-click", "15aa66")
        time.sleep(4)
        guest.screen("downloaded")
        print("PASS HTTP, Chromium rendering, pointer forwarding and JavaScript", flush=True)
    finally:
        guest.close()

    def read(name):
        return subprocess.check_output(["debugfs", "-R", f"cat /home/aether/{name}", disk],
                                       stderr=subprocess.DEVNULL)

    assert read("Downloads/test.txt").strip() == b"hello aether"
    assert read("test.txt").strip() == b"hello aether"
    assert read("copy.txt").strip() == b"HELLO AETHER"
    assert read("pyversion").startswith(b"Python 3.")
    assert read("jqversion").startswith(b"jq-")
    assert b"tree v" in read("installed")
    print("PASS ext4 persistence, Nano, Bash, pipes, downloads and package installation")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as temp:
        check(Path(temp))
