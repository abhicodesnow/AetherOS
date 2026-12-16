"""Check the Bash package entry points without installing anything on the host."""
from contextlib import redirect_stderr
from io import StringIO
from pathlib import Path
import sys
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/guest"))
import packages


def check():
    for request, expected in [
        ("apk add Python3", "add python3"),
        ("apk add python", "add python3"),
        ("apk add --no-cache ./local.apk", "add --no-cache ./local.apk"),
        ("apk add cmd:cc zlib=1.3", "add cmd:cc zlib=1.3"),
        ("apt-get -y install python3 python3-venv python3-pip python3-requests",
         "add python3 py3-pip py3-requests"),
        ("apt install --yes build-essential libssl-dev g++", "add build-base openssl-dev g++"),
        ("apt remove pip3", "del py3-pip"),
        ("apt search python", "search python"),
        ("apt list --installed", "list --installed"),
        ("apt update", "update"),
        ("snap list", "list --installed"),
        ("snap install node --classic", "add nodejs"),
        ("snap find editor", "search editor"),
    ]:
        tool, *args = request.split()
        assert packages.translate(tool, args) == expected.split(), request

    with patch.object(packages.os, "execv") as run, patch.object(packages.os, "geteuid", return_value=1000):
        for request in ["apk add world", "apt install", "apt remove python3-venv", "apt install --root /",
                        "apt install ./file.deb", "apt install x;echo", "snap install app.snap",
                        "snap install --dangerous tool", "apt update jq"]:
            tool, *args = request.split()
            error = StringIO()
            with redirect_stderr(error):
                assert packages.main(tool, args) == 2, request
            assert error.getvalue(), request
            run.assert_not_called()
        with redirect_stderr(StringIO()):
            packages.main("apt", ["install", "-y", "jq"])
            run.assert_called_once_with("/usr/bin/doas", ["/usr/bin/doas", "/sbin/apk", "add", "jq"])
            run.reset_mock()
            packages.main("apt", ["search", "jq"])
            run.assert_called_once_with("/sbin/apk", ["/sbin/apk", "search", "jq"])
    print("PASS package aliases, native APK syntax, argument checks and privilege selection")


if __name__ == "__main__":
    check()
