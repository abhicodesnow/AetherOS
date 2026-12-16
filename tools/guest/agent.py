"""PTYs and workspace RPC, executed by the companion VM only."""
import base64
import os
import pty
import pwd
import select
import fcntl
import socket
import sys
import termios
import time
import traceback

import pyte
from files import Files

KEYS = {8: b"\x7f", 10: b"\r", 258: b"\033[A", 259: b"\033[B", 260: b"\033[D",
        261: b"\033[C", 276: b"\033[H", 277: b"\033[F", 278: b"\033[3~",
        279: b"\033[5~", 280: b"\033[6~"}
COLORS = ["default", "black", "red", "green", "brown", "blue", "magenta", "cyan", "white"]


def write_all(fd, data):
    data = memoryview(data)
    while data:
        data = data[os.write(fd, data):]


def emit(tag, data=b""):
    if isinstance(data, str):
        data = data.encode("ascii", "replace")
    packet = b"W" + tag.encode() + base64.b64encode(data) + b"\n"
    fcntl.lockf(lock, fcntl.LOCK_EX)
    try:
        write_all(port, packet)
    finally:
        fcntl.lockf(lock, fcntl.LOCK_UN)


def become(name):
    account = pwd.getpwnam(name)
    os.initgroups(name, account.pw_gid)
    os.setgid(account.pw_gid)
    os.setuid(account.pw_uid)
    os.environ.update(HOME=account.pw_dir, USER=name, LOGNAME=name, SHELL="/bin/bash",
                      LANG="C.UTF-8", TERM="xterm-256color")
    os.chdir(account.pw_dir)


def colour(name):
    name = name.removeprefix("bright")
    return COLORS.index(name) if name in COLORS else 0


GLYPHS = str.maketrans("│─└┘├┤┌┐┬┴┼━┃", "|-+++++++++-|")


FRAME_INTERVAL = 1 / 60


class Terminal:
    def __init__(self, tag, args, width, height):
        self.tag = tag
        self.screen = pyte.HistoryScreen(width, height, history=1000)
        self.stream = pyte.ByteStream(self.screen)
        self.pid, self.fd = pty.fork()
        if not self.pid:
            termios.tcsetwinsize(0, (height, width))
            os.execvp(args[0], args)
        self.screen.write_process_input = lambda s: write_all(self.fd, s.encode())
        self.pending = True
        self.last = 0

    def resize(self, width, height):
        if (width, height) != (self.screen.columns, self.screen.lines):
            termios.tcsetwinsize(self.fd, (height, width))
            self.screen.resize(height, width)
        self.screen.dirty.update(range(height))
        self.pending = True

    def key(self, n):
        if 513 <= n <= 538:
            write_all(self.fd, bytes([n-512]))
        elif self.tag == "T" and n in (279, 280):
            (self.screen.prev_page if n == 279 else self.screen.next_page)()
            self.pending = True
        elif n in KEYS or 0 <= n < 128:
            write_all(self.fd, KEYS[n] if n in KEYS else bytes([n]))

    def paint(self):
        if not self.pending or time.monotonic() - self.last < FRAME_INTERVAL:
            return
        s = self.screen
        buf = bytearray([s.columns, s.lines, min(s.cursor.x, s.columns-1), s.cursor.y, s.cursor.hidden])
        for y in sorted(s.dirty):
            if not 0 <= y < s.lines:
                continue
            buf.append(y)
            row = s.buffer[y]
            for x in range(s.columns):
                cell = row[x]
                fg, bg = colour(cell.fg), colour(cell.bg)
                if cell.reverse:
                    fg, bg = bg or 1, fg or 8
                value = ord(cell.data[0].translate(GLYPHS)) if cell.data else 32
                buf.append(value if 32 <= value < 127 else 63)
                buf.append(fg + 16*bg)
        s.dirty.clear()
        emit(self.tag, buf)
        self.last = time.monotonic()
        self.pending = False


def main():
    global port, lock
    lock = os.memfd_create("frame-lock")
    port = os.open(sys.argv[1], os.O_RDWR)
    web, worker = socket.socketpair()
    if not os.fork():
        web.close()
        become("browser")
        from web import browser
        try:
            browser(worker, emit)
        except Exception:
            traceback.print_exc()
            emit("E", "Browser stopped. Reboot the workspace to retry.")
        os._exit(0)
    worker.close()
    become("aether")
    terminals = {}

    def edit(path):
        if "N" in terminals:
            raise ValueError("Finish editing the current file first")
        terminals["N"] = Terminal("N", ["nano", "--", str(path)], 72, 20)

    files = Files(emit, edit)
    pending = b""
    emit("R")
    while True:
        # Sleep until input or the first pending paint, including a trailing
        # keystroke with no further PTY traffic to wake this loop.
        deadline = min((t.last + FRAME_INTERVAL for t in terminals.values() if t.pending), default=None)
        timeout = None if deadline is None else max(0, deadline - time.monotonic())
        ready, _, _ = select.select([port, *[t.fd for t in terminals.values()]], [], [], timeout)
        if port in ready:
            block = os.read(port, 8192)
            if not block:
                return
            pending += block
            while b"\n" in pending:
                raw, pending = pending.split(b"\n", 1)
                command, _, arg = raw.decode("ascii", "replace").partition(" ")
                try:
                    if command == "halt":
                        return
                    if command == "ping":
                        emit("R")
                    elif command in ("T", "N"):
                        w, h = map(int, arg.split())
                        w, h = min(160, max(20, w)), min(48, max(4, h))
                        if command in terminals:
                            terminals[command].resize(w, h)
                        elif command == "T":
                            terminals["T"] = Terminal("T", ["bash", "--rcfile", "/run/terminal.sh", "-i"], w, h)
                    elif command in ("key", "edit"):
                        term = terminals.get("T" if command == "key" else "N")
                        if term:
                            term.key(int(arg))
                    elif command == "file":
                        files.request(arg)
                    elif command == "web":
                        web.sendall(arg.encode() + b"\n")
                except (ValueError, OSError, RuntimeError) as exc:
                    emit("E" if command == "web" else "X", str(exc))
        for key, term in list(terminals.items()):
            if term.fd in ready:
                try:
                    chunk = os.read(term.fd, 32768)
                except OSError:
                    chunk = b""
                if not chunk:
                    os.close(term.fd)
                    os.waitpid(term.pid, 0)
                    del terminals[key]
                    emit("Q", key)
                    if key == "N":
                        try:
                            files.refresh(files.path, files.offset)
                        except (OSError, ValueError) as exc:
                            emit("X", str(exc))
                    continue
                term.stream.feed(chunk)
                term.pending = True
            term.paint()


if __name__ == "__main__":
    main()
