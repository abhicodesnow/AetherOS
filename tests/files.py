"""Offline checks for the Files controller using a private temporary home."""
import importlib.util
from pathlib import Path
import tempfile
from unittest.mock import patch

spec = importlib.util.spec_from_file_location("guest_files", Path(__file__).resolve().parents[1] / "tools/guest/files.py")
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


def check():
    with tempfile.TemporaryDirectory() as tmp, patch.object(Path, "home", return_value=Path(tmp)):
        home = Path(tmp)
        opened, listing = [], []
        view = module.Files(lambda tag, text: listing.append(text), opened.append)

        def invoke(action, name="", value=""):
            row = view.entries.index(view.path / name) if name else 0
            view.request(f"{action} {view.token} {row} {value}")

        def reject(command):
            try:
                view.request(command)
            except ValueError:
                return
            raise AssertionError(command)

        invoke("mkdir", value="my docs")
        invoke("touch", value="note.txt")
        note = home / "note.txt"
        note.write_text("persistent content")
        invoke("open", note.name)
        assert opened == [note]
        invoke("copy", note.name)
        invoke("open", "my docs")
        invoke("paste")
        reject(f"paste {view.token} 0 ")
        assert (view.path / note.name).read_text() == note.read_text()
        invoke("rename", note.name, "edited.txt")
        invoke("cut", "edited.txt")
        invoke("goto", value="..")
        invoke("paste")
        assert (home / "edited.txt").read_text() == note.read_text()
        assert not (home / "my docs/edited.txt").exists()
        reject(f"touch {view.token} 0 ../escape")
        reject(f"rename {view.token} 0 note.txt")
        reject(f"delete {view.token-1} 1 ")
        invoke("copy", "my docs")
        invoke("open", "my docs")
        reject(f"paste {view.token} 0 ")
        invoke("goto", value="..")
        (home / "link").symlink_to(home / "my docs")
        invoke("hidden")
        invoke("delete", "link")
        assert (home / "my docs").is_dir()
        invoke("delete", "my docs")
        assert not (home / "my docs").exists()
        view.request("list 0 1 ")
        invoke("page", value="1")
        assert view.offset == 1 and len(view.entries) == 1 and "note.txt" in listing[-1]
    print("PASS file operations, stale selections, symlinks and pagination")


if __name__ == "__main__":
    check()
