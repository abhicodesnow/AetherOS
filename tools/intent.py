"""Translate a single line to an allowlisted guest command. Never execute it."""
import argparse
import json
import re
from pathlib import Path
import socket
import time
from urllib.request import Request, urlopen

ACTIONS = ("ps", "memory", "run", "snapshot", "rewind", "increment", "status")
PHRASES = {
    "ps": ("list processes", "show processes", "running tasks"),
    "memory": ("memory usage", "free memory", "show memory"),
    "run": ("run demo", "run wasm", "launch demo"),
    "snapshot": ("take a snapshot", "save state", "create checkpoint"),
    "rewind": ("restore snapshot", "roll back", "undo changes"),
    "increment": ("increment counter", "increase value"),
    "status": ("system status", "show status"),
}


def translate(text, model=None):
    normalized = " ".join(text.lower().strip(" .?!").split())
    for name, examples in PHRASES.items():
        if normalized in (name, *examples):
            return name
    if model:
        task = {"model": model, "stream": False, "options": {"temperature": 0},
                "prompt": f"Choose exactly one command from {', '.join(ACTIONS)} or reject. "
                          f"Return only its name. User request: {text}"}
        req = Request("http://127.0.0.1:11434/api/generate", data=json.dumps(task).encode(),
                      headers={"Content-Type": "application/json"})
        try:
            with urlopen(req, timeout=10) as result:
                answer = json.loads(result.read(65536)).get("response")
                if isinstance(answer, str) and answer.strip() in ACTIONS:
                    return answer.strip()
        except (OSError, ValueError, AttributeError):
            pass
    return "reject"


def serve(path, model=None):
    with socket.socket(socket.AF_UNIX) as client:
        for _ in range(200):
            try:
                client.connect(str(path))
                break
            except (FileNotFoundError, ConnectionRefusedError):
                time.sleep(0.05)
        else:
            raise TimeoutError("No QEMU intent socket")
        with client.makefile("rb") as stream:
            # OVMF also writes boot diagnostics to virtconsole. Only process
            # explicitly framed guest messages, and echo their request IDs.
            while line := stream.readline(256):
                request = re.fullmatch(rb"AE1 ([0-9a-f]{8}) ([ -~]{1,127})\n", line)
                if not request:
                    continue
                action = translate(request[2].decode("ascii"), model)
                client.sendall(request[1] + b" " + action.encode("ascii") + b"\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("socket", type=Path)
    parser.add_argument("--model")
    options = parser.parse_args()
    serve(options.socket, options.model)
