"""Exercise the real compositor, keyboard, intent bridge and runtime in QEMU."""
import os
import re
from pathlib import Path
import signal
import socket
import subprocess
import sys
import tempfile
import time

from boot import ROOT, BUILD


class Guest:
    def __init__(self, *options, model=None):
        self.temp = tempfile.TemporaryDirectory()
        self.socket = Path(self.temp.name) / "monitor"
        name = "iso-only" if "--iso-only" in options else "desktop"
        if model:
            name = "model"
        self.log = BUILD / (name + ("-bios" if "--bios" in options else "") + ".log")
        self.log_file = self.log.open("wb")
        env = dict(os.environ)
        env.pop("AETHER_MODEL", None)
        if model:
            env["AETHER_MODEL"] = model
        self.start = time.perf_counter()
        self.proc = subprocess.Popen(
            [sys.executable, ROOT / "tools/qemu.py", "--monitor", self.socket, "--disposable", *options],
            stdin=subprocess.PIPE, stdout=self.log_file, stderr=subprocess.STDOUT, env=env, start_new_session=True)
        self.monitor = socket.socket(socket.AF_UNIX)
        self.monitor.settimeout(4)

    def wait(self, marker, offset=0, timeout=8):
        end = time.monotonic() + timeout
        while time.monotonic() < end and self.proc.poll() is None:
            output = self.log.read_bytes()[offset:]
            # UART output can be read halfway through a measurement. Only
            # release the caller once the line containing its marker is complete.
            position = output.find(marker.encode())
            if position >= 0 and b"\n" in output[position:]:
                return
            if b"[panic]" in output:
                break
            time.sleep(0.005)
        raise RuntimeError(f"Missing {marker!r}\n{self.log.read_text(errors='replace')[-1800:]}")

    def connect(self):
        self.wait("AetherOS | x86_64", timeout=45)
        self.kernel_entry = time.perf_counter() - self.start
        self.wait("AetherShell ready", timeout=30)
        self.prompt = time.perf_counter() - self.start
        self.wait("[desktop] ready", timeout=30)
        elapsed = time.perf_counter() - self.start
        self.monitor.connect(str(self.socket))
        self.read_prompt()
        self.wait("Hello from WebAssembly")
        print(f"Desktop ready after {elapsed:.3f}s including firmware", flush=True)
        return elapsed

    def read_prompt(self):
        received = bytearray()
        while not received.endswith(b"(qemu) "):
            block = self.monitor.recv(8192)
            if not block:
                raise RuntimeError("QEMU monitor closed")
            received.extend(block)
        return received

    def hmp(self, command):
        self.monitor.sendall(command.encode() + b"\n")
        return self.read_prompt()

    def screen(self, name):
        time.sleep(.25)
        path = BUILD / f"{name}.ppm"
        path.unlink(missing_ok=True)
        self.hmp(f"screendump {path}")
        content = path.read_bytes()
        if not content.startswith(b"P6\n1280 800\n255\n") or len(set(content[-200000:])) < 32:
            raise RuntimeError("Expected a rendered 1280x800 desktop")
        return content

    def serial(self, command, expected, timeout=8):
        offset = self.log.stat().st_size
        self.proc.stdin.write((command + "\n").encode())
        self.proc.stdin.flush()
        self.wait(expected, offset, timeout)

    def keys(self, spec):
        for key in spec.split():
            self.hmp(f"sendkey {key} 25")
            time.sleep(.06)

    def click(self, dx, dy):
        offset = self.log.stat().st_size
        self.hmp(f"mouse_move {dx} {dy}")
        time.sleep(.13)
        self.hmp("mouse_button 1")
        time.sleep(.13)
        self.hmp("mouse_button 0")
        return offset

    def close(self):
        try:
            self.monitor.sendall(b"quit\n")
            # Keep the monitor open until QEMU has consumed the command.
            self.proc.wait(timeout=5)
        except (OSError, subprocess.TimeoutExpired):
            if self.proc.poll() is None:
                os.killpg(self.proc.pid, signal.SIGTERM)
                self.proc.wait(timeout=5)
        finally:
            self.monitor.close()
            self.log_file.close()
            self.temp.cleanup()


def check():
    guest = Guest()
    try:
        guest.connect()
        initial = guest.screen("desktop")
        guest.keys("p s ret")
        guest.wait("compositor")
        guest.wait("[input] PS/2 IRQ acknowledged")
        guest.serial("ps | where name=wasm | count", "1 process")
        guest.keys("tab")
        guest.wait("[workspace] runtime")
        time.sleep(.35)
        def pixels(name):
            screen = guest.screen(name)
            start = len(screen) - 1280*800*3
            return b"".join(screen[start+(row*1280+150)*3:start+(row*1280+720)*3]
                            for row in range(215,490))
        original = pixels("runtime")
        guest.wait("Snapshot saved. Counter = 1", guest.click(-98, -138))
        guest.wait("Runtime counter = 2", guest.click(102, 0))
        time.sleep(.3)
        if pixels("runtime-next") == original:
            raise RuntimeError("Application surface did not change")
        guest.wait("State restored. Counter = 1", guest.click(102, 0))
        time.sleep(.3)
        if pixels("runtime-restored") != original:
            raise RuntimeError("Application pixels changed after rewind")
        guest.keys("tab")
        guest.wait("[workspace] terminal")
        guest.serial("snapshot", "Snapshot saved. Counter = 1")
        guest.serial("increment", "Runtime counter = 2")
        guest.serial("snapshot", "Snapshot saved. Counter = 2")
        guest.serial("increment", "Runtime counter = 3")
        guest.screen("checkpoints")
        guest.serial("rewind 1", "State restored. Counter = 1")
        guest.serial("snapshot", "Snapshot saved. Counter = 1")
        guest.serial("increment", "Runtime counter = 2")
        guest.serial("crash", "State restored. Counter = 1")
        guest.screen("recovery")
        guest.serial("intent take a snapshot", "Confirm? [yes/no]")
        guest.serial("no", "Plan cancelled.")
        guest.serial("intent show memory", "Preview  memory")
        guest.serial("yes", "frames   ")
        guest.serial("intent unknown operation", "No permitted plan")
        guest.serial("fault disk", "[supervisor] disk restarted")
        guest.serial("run", "Hello from WebAssembly")
        guest.serial("fault serial", "[supervisor] serial restarted")
        guest.serial("intent show memory", "Preview  memory")
        guest.serial("no", "Plan cancelled.")
        guest.serial("fault input", "[supervisor] input restarted")
        guest.serial("status", "CPUs")
        guest.serial("fault wasm", "[supervisor] wasm restarted")
        guest.serial("increment", "Runtime counter = 2")
        for service in ("disk", "serial", "input", "wasm"):
            sample = re.search(rf"\[supervisor\] {service} restarted us=(\d+)", guest.log.read_text())
            if not sample or int(sample[1]) >= 100000:
                raise RuntimeError(f"Missing or slow restart of {service}")
        guest.keys("f12")
        hidden = guest.screen("expanded")
        # HUD off expands the terminal across its old right boundary.
        offset = len(initial) - 1280 * 800 * 3 + (250*1280 + 830)*3
        if initial[offset:offset+150] == hidden[offset:offset+150]:
            raise RuntimeError("F12 did not change the HUD")
        guest.keys("f12 meta_l-spc")
        guest.screen("palette")
        guest.keys("m e m ret")
        guest.wait("> memory")
        print("PASS desktop input, process pipeline, COW history, crash rewind and intent confirmation")
    finally:
        guest.close()


if __name__ == "__main__":
    check()
    guest = Guest("--iso-only")
    try:
        guest.connect()
        guest.wait("[vfs] disk unavailable, using /ram/DEMO.WAS")
        guest.serial("snapshot", "Snapshot saved. Counter = 1")
        guest.serial("increment", "Runtime counter = 2")
        guest.serial("rewind", "State restored. Counter = 1")
        print("PASS standalone ISO with RAM-backed application")
    finally:
        guest.close()
