"""Translate a single line to an allowlisted guest command. Never execute it."""
import argparse
import json
import re
from pathlib import Path
import socket
import time
import threading
from http.client import HTTPConnection, HTTPException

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
        task = {"model": model, "stream": False, "keep_alive": "2m",
                "options": {"temperature": 0, "num_ctx": 1024, "num_predict": 12},
                "format": {"type": "string", "enum": [*ACTIONS, "reject"]},
                "system": "Classify an AetherOS request. Return one JSON string. "
                          "ps lists tasks, memory shows RAM, run launches the demo, "
                          "snapshot saves state, rewind restores it, increment adds one "
                          "to the counter, status reports system health. "
                          "Reject ambiguous, unsupported or compound actions.",
                "prompt": text}
        # Connect directly to loopback. Ignore proxy settings and redirects.
        connection = HTTPConnection("127.0.0.1", 11434, timeout=45)
        try:
            connection.request("POST", "/api/generate", json.dumps(task),
                               {"Content-Type": "application/json"})
            result = connection.getresponse()
            if result.status != 200:
                return "reject"
            body = result.read(65537)
            if len(body) <= 65536:
                answer = json.loads(body).get("response")
                if isinstance(answer, str) and answer.strip().startswith('"'):
                    answer = json.loads(answer)
                if isinstance(answer, str) and answer.strip() in ACTIONS:
                    return answer.strip()
        except (HTTPException, OSError, ValueError, AttributeError, RecursionError):
            pass
        finally:
            connection.close()
    return "reject"


def serve(path, model=None, workspace=None):
    with socket.socket(socket.AF_UNIX) as client:
        for _ in range(200):
            try:
                client.connect(str(path))
                break
            except (FileNotFoundError, ConnectionRefusedError):
                time.sleep(0.05)
        else:
            raise TimeoutError("No QEMU intent socket")
        lock = threading.Lock()

        def send(data):
            with lock:
                client.sendall(data)

        if workspace:
            threading.Thread(target=workspace.relay, args=(send,), daemon=True).start()
        with client.makefile("rb") as stream:
            # OVMF also writes boot diagnostics to virtconsole. Only process
            # explicitly framed guest messages, and echo their request IDs.
            while line := stream.readline(1024):
                if workspace and line.startswith(b"AW ") and line.endswith(b"\n"):
                    workspace.request(line[3:], send)
                    continue
                request = re.fullmatch(rb"AE1 ([0-9a-f]{8}) ([ -~]{1,127})\n", line)
                if not request:
                    continue
                action = translate(request[2].decode("ascii"), model)
                send(request[1] + b" " + action.encode("ascii") + b"\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("socket", type=Path)
    parser.add_argument("--model")
    options = parser.parse_args()
    serve(options.socket, options.model)
