"""Workspace file operations. This module runs with the desktop user's Linux uid."""
from pathlib import Path
import os
import shutil
import stat


def display(value):
    return "".join(c if " " <= c <= "~" else "?" for c in str(value))


class Files:
    def __init__(self, send, edit):
        self.send, self.edit = send, edit
        self.path = Path.home()
        self.offset = self.token = 0
        self.entries = []
        self.clip = None
        self.hidden = False
        self.count = 10

    def refresh(self, path, offset=0):
        path = path.resolve()
        entries = sorted((p for p in path.iterdir() if self.hidden or not p.name.startswith(".")),
                         key=lambda p: (not p.is_dir(), p.name.casefold()))
        self.token += 1
        self.offset = min(max(0, offset), max(0, (len(entries)-1)//self.count*self.count))
        self.path = path
        self.entries = entries[self.offset:self.offset + self.count]
        free = shutil.disk_usage(path).free >> 20
        header = [self.token, self.offset, len(entries), free, display(path),
                  display(self.clip[0].name) if self.clip else "", int(self.hidden)]
        rows = ["\t".join(map(str, header))]
        for entry in self.entries:
            try:
                info = entry.lstat()
                kind = "d" if entry.is_dir() else "f" if stat.S_ISREG(info.st_mode) else "l"
                rows.append(f"{kind}\t{info.st_size}\t{stat.filemode(info.st_mode)}\t{display(entry.name)}")
            except FileNotFoundError:
                raise ValueError("Folder changed. Refresh to try again.") from None
        self.send("F", "\n".join(rows))

    def request(self, command):
        action, token, row, arg = command.split(" ", 3)
        row = int(row)
        if action == "list":
            self.count = min(24, max(1, row))
            return self.refresh(self.path, self.offset)
        if int(token) != self.token:
            raise ValueError("Folder changed. Refresh and select the item again.")
        if action == "goto":
            target = self.path / Path(arg).expanduser()
            return self.refresh(target)
        if action == "page":
            return self.refresh(self.path, self.offset + int(arg)*self.count)
        if action == "hidden":
            self.hidden = not self.hidden
        elif action == "paste":
            if not self.clip:
                raise ValueError("Choose Copy or Cut first")
            src, cut = self.clip
            dst = self.path / src.name
            if os.path.lexists(dst):
                raise ValueError("Name already exists")
            if not src.is_symlink() and src.is_dir() and src in dst.parents:
                raise ValueError("Cannot paste a folder into itself")
            if cut:
                shutil.move(src, dst)
                self.clip = None
            elif src.is_dir() and not src.is_symlink():
                shutil.copytree(src, dst, symlinks=True)
            elif src.is_file() or src.is_symlink():
                shutil.copy2(src, dst, follow_symlinks=False)
            else:
                raise ValueError("Select a regular file or directory")
        else:
            if action in ("mkdir", "touch", "rename"):
                if not arg or arg in (".", "..") or "/" in arg:
                    raise ValueError("Enter a single file or folder name")
                dst = self.path / arg
                if os.path.lexists(dst):
                    raise ValueError("Name already exists")
            if action == "mkdir":
                dst.mkdir()
            elif action == "touch":
                dst.touch(exist_ok=False)
            else:
                if not 0 <= row < len(self.entries):
                    raise ValueError("Select a file or folder")
                src = self.entries[row]
                if action == "open":
                    if src.is_dir():
                        return self.refresh(src)
                    if not src.is_file() or src.stat().st_size > 2**20:
                        raise ValueError("Use Bash to open large or special files")
                    with src.open("rb") as stream:
                        if b"\0" in stream.read(8192):
                            raise ValueError("Binary file. Use Bash to inspect it.")
                    return self.edit(src)
                if action == "rename":
                    src.rename(dst)
                elif action in ("copy", "cut"):
                    self.clip = (src, action == "cut")
                elif action == "delete":
                    if src.is_dir() and not src.is_symlink():
                        shutil.rmtree(src)
                    else:
                        src.unlink()
                else:
                    raise ValueError("Unknown operation")
        self.refresh(self.path, self.offset)
