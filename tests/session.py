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
    def __init__(self, *options, model=None, disk=None, log_name=None):
        self.mouse = (640, 684)
        self.temp = tempfile.TemporaryDirectory()
        self.socket = Path(self.temp.name) / "monitor"
        name = "iso-only" if "--iso-only" in options else "desktop"
        if model:
            name = "model"
        self.log = BUILD / ((log_name or name) + ("-bios" if "--bios" in options else "") + ".log")
        self.log_file = self.log.open("wb")
        env = dict(os.environ)
        env.pop("AETHER_MODEL", None)
        if model:
            env["AETHER_MODEL"] = model
        self.start = time.perf_counter()
        storage = ["--disk", disk] if disk else ["--disposable"]
        self.proc = subprocess.Popen(
            [sys.executable, ROOT / "tools/qemu.py", "--monitor", self.socket, *storage, *options],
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

    def move(self, x, y):
        old_x, old_y = self.mouse
        while (x, y) != (old_x, old_y):
            dx = min(90, max(-90, x-old_x))
            dy = min(90, max(-90, y-old_y))
            self.hmp(f"mouse_move {dx} {dy}")
            old_x += dx
            old_y += dy
            time.sleep(.025)
        self.mouse = x, y

    def click(self, x, y):
        offset = self.log.stat().st_size
        self.move(x, y)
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


def region(screen, x, y, w, h):
    start = len(screen) - 1280*800*3
    return b"".join(screen[start+(row*1280+x)*3:start+(row*1280+x+w)*3]
                    for row in range(y, y+h))


def check_apps(disk):
    guest = Guest(disk=disk, log_name="utilities")
    try:
        guest.connect()
        guest.wait("[open] Notes", guest.click(62, 101))
        guest.keys("h e l l o spc a e t h e r")
        guest.wait("[notes] saved")
        saved = region(guest.screen("note"), 397, 265, 300, 36)
        guest.keys("meta_l-left")
        left = region(guest.screen("snapped"), 144, 202, 135, 100)
        guest.keys("meta_l-right")
        if left == region(guest.screen("swapped"), 144, 202, 135, 100):
            raise RuntimeError("Window did not snap to both sides")
        guest.keys("esc")
        guest.wait("[open] Calculator", guest.click(62, 205))
        guest.keys("4 2 shift-8 2 ret")
        answer = region(guest.screen("calculated"), 560, 218, 240, 57)
        guest.keys("c 8 4")
        if answer != region(guest.screen("expected"), 560, 218, 240, 57):
            raise RuntimeError("Calculator did not display 42 * 2 = 84")
        guest.keys("c")
        if answer == region(guest.screen("cleared"), 560, 218, 240, 57):
            raise RuntimeError("Calculator display did not clear")
        # Drag, maximize, restore, then close using title-bar buttons.
        guest.move(605, 162)
        guest.hmp("mouse_button 1")
        guest.move(685, 192)
        guest.hmp("mouse_button 0")
        guest.click(829, 193)
        maximized = region(guest.screen("maximized"), 140, 250, 75, 40)
        guest.click(1215, 64)
        if maximized == region(guest.screen("restored"), 140, 250, 75, 40):
            raise RuntimeError("Window failed to maximize and restore")
        guest.click(863, 193)
        guest.wait("[open] Sketch", guest.click(62, 309))
        blank = region(guest.screen("canvas"), 540, 366, 110, 60)
        guest.move(510, 380)
        guest.hmp("mouse_button 1")
        guest.move(680, 412)
        guest.hmp("mouse_button 0")
        if blank == region(guest.screen("stroke"), 540, 366, 110, 60):
            raise RuntimeError("Sketch did not draw a stroke")
        guest.click(827, 209)
        if blank != region(guest.screen("undo"), 540, 366, 110, 60):
            raise RuntimeError("Sketch undo failed")
        guest.keys("esc")
        guest.wait("[open] Settings", guest.click(62, 621))
        light = region(guest.screen("summit"), 966, 352, 126, 130)
        # All six wallpapers have distinct pixels outside Settings. Avoid its shadow.
        backgrounds = {region(guest.screen("gallery"), 966, 352, 126, 130)}
        for x, y, name in [(630, 300, "orbit"), (450, 430, "dunes"), (640, 430, "aurora"),
                           (830, 430, "silk"), (795, 300, "dusk")]:
            guest.wait("[desktop] appearance saved", guest.click(x, y))
            backgrounds.add(region(guest.screen(name), 966, 352, 126, 130))
        assert len(backgrounds) == 6, "Wallpaper previews must select distinct backgrounds"
        dusk = region(guest.screen("dusk"), 966, 352, 126, 130)
        if light == dusk:
            raise RuntimeError("Wallpaper selection failed")
        guest.click(830, 211)
        for y in (286, 358, 430, 502):
            guest.wait("[desktop] appearance saved", guest.click(875, y))
        guest.move(750, 550)
        preferences = region(guest.screen("preferences"), 850, 260, 66, 264)
        guest.keys("esc")
        guest.click(1061, 18)
        guest.wait("[desktop] appearance saved", guest.click(1137, 215))
        guest.screen("appearance")
        guest.keys("esc")
        night = region(guest.screen("night"), 25, 2, 115, 31)
    finally:
        guest.close()

    guest = Guest(disk=disk, log_name="persistence")
    try:
        guest.connect()
        restored = guest.screen("personalized")
        if dusk != region(restored, 966, 352, 126, 130) or night != region(restored, 25, 2, 115, 31):
            raise RuntimeError("Wallpaper or dark mode did not survive a restart")
        # Return to the original colors before comparing the saved text pixels.
        guest.click(1061, 18)
        guest.wait("[desktop] appearance saved", guest.click(1137, 215))
        guest.keys("esc")
        if region(guest.screen("day"), 25, 2, 115, 31) == night:
            raise RuntimeError("Dark mode did not change the menu bar")
        guest.wait("[open] Settings", guest.click(62, 621))
        guest.click(830, 211)
        guest.move(750, 550)
        assert preferences == region(guest.screen("preferences-restored"), 850, 260, 66, 264)
        guest.wait("[desktop] appearance saved", guest.click(832, 575))
        guest.move(750, 550)
        assert preferences != region(guest.screen("preferences-defaults"), 850, 260, 66, 264)
        guest.click(911, 154)  # Close Settings before testing the overview window count.
        print("PASS wallpaper gallery, preferences persistence and reset")
        guest.click(194, 16)
        guest.screen("launcher")
        guest.wait("[open] Notes", guest.click(422, 280))
        guest.move(240, 660)  # Keep the pointer outside the text comparison.
        if saved != region(guest.screen("loaded"), 397, 265, 300, 36):
            raise RuntimeError("Note did not survive a reboot")
        guest.keys("backspace")
        if saved == region(guest.screen("edited"), 397, 265, 300, 36):
            raise RuntimeError("Note display did not update")
        print("PASS launcher, persistent note, calculator, window controls, painting and wallpaper")
        guest.keys("esc")
        check_controls(guest)
    finally:
        guest.close()


def check_controls(guest):
    guest.wait("[open] Clock", guest.click(1080, 110))
    guest.click(695, 294)
    zero = region(guest.screen("stopwatch"), 488, 342, 310, 89)
    guest.click(585, 478)
    time.sleep(1.5)
    if zero == region(guest.screen("counting"), 488, 342, 310, 89):
        raise RuntimeError("Stopwatch did not advance")
    guest.click(696, 478)
    if zero != region(guest.screen("reset"), 488, 342, 310, 89):
        raise RuntimeError("Stopwatch did not reset")

    guest.keys("esc")
    guest.wait("[open] Calendar", guest.click(1120, 186))
    before = region(guest.screen("today"), 450, 210, 210, 60)
    guest.keys("right")
    if before == region(guest.screen("nextmonth"), 450, 210, 210, 60):
        raise RuntimeError("Calendar did not advance")
    guest.click(756, 242)
    if before != region(guest.screen("thismonth"), 450, 210, 210, 60):
        raise RuntimeError("Calendar did not return to today")

    guest.keys("esc")
    guest.wait("[open] Drivers", guest.click(166, 621))
    offset = guest.click(833, 331)
    guest.screen("confirm")
    if b"fault disk" in guest.log.read_bytes()[offset:]:
        raise RuntimeError("Drivers failed to wait for confirmation")
    guest.wait("[supervisor] disk restarted", guest.click(833, 331))
    guest.keys("esc")
    guest.wait("[open] IPC Flow", guest.click(166, 413))
    guest.wait("Hello from WebAssembly", guest.click(466, 531))
    print("PASS stopwatch, calendar, driver fault confirmation and IPC reload")
    guest.keys("esc")
    guest.wait("[open] Kernel", guest.click(1090, 281))
    guest.keys("meta_l-tab")
    guest.screen("window-overview")
    offset = guest.log.stat().st_size
    # The six windows fill one row and half of the next. Moving down
    # from the last column should land on the last tile in row two.
    guest.keys("right right right down up ret")
    guest.wait("[open] IPC Flow", offset)
    offset = guest.log.stat().st_size
    guest.keys("alt-tab")
    guest.wait("[open] Kernel", offset)
    guest.click(301, 16)
    with_widgets = region(guest.screen("with-widgets"), 1028, 72, 180, 122)
    guest.click(1061, 18)
    guest.wait("[desktop] appearance saved", guest.click(1137, 256))
    guest.keys("esc")
    if with_widgets == region(guest.screen("without-widgets"), 1028, 72, 180, 122):
        raise RuntimeError("Widget toggle did not change the desktop")
    print("PASS restored appearance, widget actions, overview and Alt+Tab")
    guest.click(1061, 18)
    guest.wait("[desktop] appearance saved", guest.click(1137, 256))
    guest.keys("esc")
    check_motion(guest)


def check_motion(guest):
    guest.wait("[desk] 2", guest.click(640, 16))
    empty = guest.screen("desk-empty")
    guest.wait("[open] Calculator", guest.click(62, 205))
    guest.keys("7 2")
    guest.move(604, 162)
    guest.hmp("mouse_button 1")
    time.sleep(.25)
    guest.move(723, 203)
    guest.screen("mid-drag")
    guest.move(864, 242)
    moved = guest.screen("dragged")
    guest.hmp("mouse_button 0")
    settled = guest.screen("released")
    # The original bounds must be clean even before releasing the pointer.
    if region(moved, 480, 165, 181, 344) != region(empty, 480, 165, 181, 344):
        raise RuntimeError("Drag left a trail across the wallpaper")
    def keypad(frame):
        return region(frame, 750, 304, 278, 310)
    if keypad(moved) != keypad(settled) or keypad(moved) == keypad(empty):
        raise RuntimeError("Dragged window did not match the final redraw")
    offset = guest.log.stat().st_size
    guest.keys("meta_l-shift-3")
    guest.wait("[desk] 3", offset)
    guest.keys("meta_l-2")
    # Compare a region below the widgets, outside the old window shadow.
    other = guest.screen("desk-two")
    if region(other, 750, 393, 245, 165) != region(empty, 750, 393, 245, 165):
        raise RuntimeError("Moved window is still present on the previous desk")
    guest.keys("meta_l-3")
    if keypad(guest.screen("desk-three")) != keypad(settled):
        raise RuntimeError("Window contents lost across desktops")
    guest.keys("esc")
    guest.wait("Snapshot saved. Counter = 1", guest.click(1222, 616))
    guest.wait("[open] Time Travel", guest.click(1080, 614))
    guest.wait("Runtime counter = 2", guest.click(561, 565))
    guest.wait("State restored. Counter = 1", guest.click(711, 565))
    print("PASS drag repaint, workspace switching, transfer and desktop checkpoint")

    for value in range(1, 5):
        guest.wait(f"Snapshot saved. Counter = {value}", guest.click(411, 565))
        guest.wait(f"Runtime counter = {value+1}", guest.click(561, 565))
    guest.move(411, 565)
    before = region(guest.screen("four-slots"), 436, 478, 450, 38)
    time.sleep(1.1)  # Timestamps have one-second resolution.
    guest.wait("Snapshot saved. Counter = 5", guest.click(411, 565))
    if region(guest.screen("rolled"), 436, 478, 450, 38) == before:
        raise RuntimeError("Saving a fifth checkpoint did not refresh the timestamps")
    guest.wait("State restored. Counter = 2", guest.click(510, 495))
    print("PASS checkpoint rollover and restore of oldest retained state")


def check():
    guest = Guest()
    try:
        guest.connect()
        guest.screen("desktop")
        guest.keys("p s ret")
        guest.wait("compositor")
        guest.wait("[input] PS/2 IRQ acknowledged")
        guest.serial("ps | where name=wasm | count", "1 process")
        guest.keys("esc")
        guest.wait("[open] Time Travel", guest.click(166, 517))
        time.sleep(.35)

        def pixels(name):
            return region(guest.screen(name), 430, 250, 420, 200)

        original = pixels("runtime")
        guest.wait("Snapshot saved. Counter = 1", guest.click(411, 565))
        guest.wait("Runtime counter = 2", guest.click(561, 565))
        time.sleep(.3)
        if pixels("runtime-next") == original:
            raise RuntimeError("Application surface did not change")
        guest.wait("State restored. Counter = 1", guest.click(711, 565))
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
        guest.wait("[open] Kernel")
        monitor = region(guest.screen("kernel"), 540, 270, 260, 150)
        guest.keys("f12")
        if monitor == region(guest.screen("hidden"), 540, 270, 260, 150):
            raise RuntimeError("F12 did not hide Kernel")
        guest.keys("meta_l-spc")
        guest.screen("palette")
        offset = guest.log.stat().st_size
        guest.keys("m e m ret")
        guest.wait("> memory", offset)
        offset = guest.log.stat().st_size
        guest.keys("meta_l-spc p s ret")
        guest.wait("> ps", offset)
        guest.wait("SERVICE", offset)
        offset = guest.log.stat().st_size
        # Results are ps, Processes and snapshot. Wrap to the last,
        # then step back to the app.
        guest.keys("meta_l-spc p s up up ret")
        guest.wait("[open] Processes", offset)
        print("PASS launcher prefix, exact command priority and arrow wraparound")
        print("PASS desktop input, process pipeline, COW history, crash rewind and intent confirmation")
    finally:
        guest.close()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as temp:
        check_apps(Path(temp) / "notes.img")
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
