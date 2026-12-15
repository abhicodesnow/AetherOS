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

    def key(second, name):
        events[round(second*FPS)] = ("hmp", "sendkey " + name + " 50")

    def command(second, text):
        for i, c in enumerate(text + "\n"):
            events[round(second*FPS)+i] = ("tty", c)

    command(5, "status")
    command(9, "ps")
    command(14, "ps | where cpu=0 | sort pid")
    command(22, "memory")
    command(27, "run")
    command(32, "fault disk")
    command(37, "run")
    command(42, "intent take a snapshot")
    command(48, "yes")
    command(52, "increment")
    key(56, "tab")
    # Click the runtime snapshot, increment and rewind controls.
    for i, dx in enumerate((-98, 102, 102)):
        frame = (59 + 4*i) * FPS
        events[frame] = ("hmp", f"mouse_move {dx} {-138 if not i else 0}")
        events[frame+4] = ("hmp", "mouse_button 1")
        events[frame+6] = ("hmp", "mouse_button 0")
    key(71, "tab")
    command(73, "crash")
    key(78, "tab")
    key(83, "tab")
    command(85, "status")
    key(90, "meta_l-spc")
    for i, c in enumerate("memory"):
        key(92+i*.25, c)
    key(96, "ret")
    key(99, "f12")
    command(101, "ps | where state=sleep | count")
    key(108, "f12")
    command(110, "intent show memory")
    command(115, "yes")
    return events


def record():
    if not shutil.which("ffmpeg"):
        raise SystemExit("FFmpeg is required for make demo")
    OUTPUT.mkdir(parents=True, exist_ok=True)
    guest = Guest()
    frame = BUILD / "capture.ppm"
    movie = BUILD / "aetheros.mp4"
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
        for marker in ("[supervisor] disk restarted", "Snapshot saved. Counter = 2",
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
