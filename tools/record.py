"""Record a two-minute tour of a disposable guest. Requires FFmpeg on the host."""
from pathlib import Path
import shutil
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from session import Guest, BUILD  # noqa: E402

FPS = 8
OUTPUT = ROOT / "docs" / "media"


def script():
    events = {}

    def schedule(frame, kind, value):
        if frame in events:
            raise ValueError(f"Overlapping tour actions at frame {frame}")
        events[frame] = kind, value

    def key(second, name):
        schedule(round(second*FPS), "hmp", "sendkey " + name + " 50")

    def command(second, text):
        for i, c in enumerate(text + "\n"):
            schedule(round(second*FPS)+i, "tty", c)

    x, y = 640, 684

    def click(second, target_x, target_y):
        nonlocal x, y
        frame = round(second*FPS)
        # Ease the guest pointer across the screen in PS/2-sized steps.
        for i in range(8):
            dx, dy = round((target_x-x)/(8-i)), round((target_y-y)/(8-i))
            schedule(frame+i-8, "hmp", f"mouse_move {dx} {dy}")
            x += dx
            y += dy
        schedule(frame, "hmp", "mouse_button 1")
        schedule(frame+2, "hmp", "mouse_button 0")

    click(4, 192, 16)
    click(7, 423, 280)
    for i, c in enumerate("aetheros project ideas"):
        key(8+i*.16, "spc" if c==" " else c)
    key(13, "meta_l-2")
    click(16, 62, 205)
    for i, c in enumerate(["4", "2", "shift-8", "2", "ret"]):
        key(17+i*.38, c)
    key(20, "meta_l-tab")
    key(21.5, "esc")
    key(21.875, "esc")
    click(23, 166, 205)
    click(27, 167, 308)
    click(31, 302, 17)
    click(33, 167, 414)
    key(35, "meta_l-tab")
    key(36.5, "esc")
    key(36.875, "esc")
    click(38, 167, 621)
    key(41, "esc")
    command(42, "status")
    command(46, "ps | where cpu=0 | sort pid")
    command(52, "fault disk")
    command(56, "run")
    command(60, "intent take a snapshot")
    command(65, "yes")
    command(68, "increment")
    key(71, "tab")
    for i in range(3):
        click(74 + 4*i, 483 + i*150, 589)
    key(85, "tab")
    command(86, "crash")
    key(89.5, "meta_l-1")
    key(91.5, "meta_l-2")
    key(92, "tab")
    key(94, "tab")
    key(96, "meta_l-spc")
    for i, c in enumerate("memory"):
        key(97+i*.25, c)
    key(100, "ret")
    command(103, "intent show memory")
    command(108, "yes")
    click(111, 302, 17)
    click(113, 1061, 18)
    click(114.5, 1137, 215)
    click(116, 1180, 130)
    click(117.5, 1100, 380)
    key(119, "esc")
    return events


def record():
    if not shutil.which("ffmpeg"):
        raise SystemExit("FFmpeg is required for make demo")
    OUTPUT.mkdir(parents=True, exist_ok=True)
    guest = Guest(log_name="tour-guest")
    frame = BUILD / "tour-frame.ppm"
    movie = BUILD / "tour-output.mp4"
    try:
        guest.wait("[ready] bootstrap CPU", timeout=45)
        guest.monitor.connect(str(guest.socket))
        guest.read_prompt()
        events = script()
        with subprocess.Popen(
                ["ffmpeg", "-loglevel", "error", "-y", "-f", "image2pipe", "-framerate", str(FPS),
                 "-vcodec", "ppm", "-i", "-", "-c:v", "libx264", "-threads", "3",
                 "-crf", "16", "-preset", "fast", "-pix_fmt", "yuv420p",
                 "-movflags", "+faststart", str(movie)], stdin=subprocess.PIPE) as encoder:
            start = time.monotonic()
            for index in range(120*FPS):
                if index in events:
                    kind, value = events[index]
                    if kind == "tty":
                        guest.proc.stdin.write(value.encode("ascii"))
                        guest.proc.stdin.flush()
                    else:
                        guest.hmp(value)
                guest.hmp(f"screendump {frame}")
                encoder.stdin.write(frame.read_bytes())
                time.sleep(max(0, start + (index+1)/FPS - time.monotonic()))
            encoder.stdin.close()
            if encoder.wait():
                raise RuntimeError("Video encoding failed")
        for marker in ("[desk] 2", "[desk] 1", "[notes] saved", "[open] Kernel", "[open] Processes", "[open] Drivers",
                       "[open] IPC Flow", "[open] Settings", "[supervisor] disk restarted", "Snapshot saved. Counter = 2",
                       "State restored. Counter = 2", "State restored. Counter = 1",
                       "Preview  memory", "frames   "):
            guest.wait(marker, timeout=1)
    finally:
        guest.close()
        frame.unlink(missing_ok=True)
    shutil.copyfile(guest.log, BUILD / "tour.log")
    shutil.copyfile(movie, OUTPUT / "aetheros.mp4")
    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-ss", "0.25", "-i", str(movie), "-t", "90",
                    "-filter_complex", "fps=4,scale=800:-1:flags=lanczos,split[a][b];"
                    "[a]palettegen=stats_mode=diff[p];[b][p]paletteuse=dither=bayer:diff_mode=rectangle",
                    str(OUTPUT / "tour.gif")], check=True)


if __name__ == "__main__":
    record()
