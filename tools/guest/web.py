"""Control Chromium over inherited private pipes inside the workspace VM."""
import os
import select
import json
import time


def chrome():
    cmd = "/usr/bin/chromium-headless-shell"
    args = [cmd, "--remote-debugging-pipe", "--disable-gpu", "--disable-dev-shm-usage",
            "--disable-background-networking", "--disable-extensions", "--no-first-run",
            "--disable-default-apps", "--window-size=864,460", "--user-data-dir=/home/browser/profile",
            "about:blank"]
    read, tx = os.pipe()
    rx, write = os.pipe()
    pid = os.posix_spawn(cmd, args, os.environ, file_actions=[
        (os.POSIX_SPAWN_DUP2, read, 3), (os.POSIX_SPAWN_DUP2, write, 4)])
    os.close(read)
    os.close(write)
    return pid, tx, rx


def browser(worker, emit):
    import base64
    import ctypes
    import io
    import urllib.parse
    from PIL import Image

    pending = worker.recv(4096)
    if not pending:
        return
    emit("L", "Starting Chromium")
    pid, tx, rx = chrome()
    session = None
    seq = 0
    queue = {}
    data = bytearray()
    frame = None
    next_capture = float("inf")
    capture_id = 0
    main_frame = None
    lz4 = ctypes.CDLL("liblz4.so.1")
    size = 864 * 460 * 4
    compressed = ctypes.create_string_buffer(lz4.LZ4_compressBound(size))

    def send(method, **params):
        nonlocal seq
        seq += 1
        msg = {"id": seq, "method": method, "params": params}
        if session and not method.startswith(("Target.", "Browser.")):
            msg["sessionId"] = session
        queue[seq] = method
        view = memoryview(json.dumps(msg).encode() + b"\0")
        while view:
            view = view[os.write(tx, view):]

    def key(n):
        if 32 <= n < 127:
            send("Input.insertText", text=chr(n))
            return
        special = {8: ("Backspace", 8), 9: ("Tab", 9), 10: ("Enter", 13), 27: ("Escape", 27),
                   258: ("ArrowUp", 38), 259: ("ArrowDown", 40), 260: ("ArrowLeft", 37),
                   261: ("ArrowRight", 39), 276: ("Home", 36), 277: ("End", 35),
                   278: ("Delete", 46), 279: ("PageUp", 33), 280: ("PageDown", 34)}
        if n not in special and not 1 <= n <= 26:
            return
        name, vk = special.get(n, (chr(n + 96), n + 64))
        params = dict(key=name, windowsVirtualKeyCode=vk, modifiers=0 if n in special else 2)
        send("Input.dispatchKeyEvent", type="keyDown", text="\r" if n == 10 else "", **params)
        send("Input.dispatchKeyEvent", type="keyUp", **params)

    def navigate(url):
        nonlocal frame, next_capture, capture_id
        frame = None
        queue.pop(capture_id, None)
        capture_id = 0
        next_capture = time.monotonic() + 10
        if "://" not in url:
            if " " in url or "." not in url:
                url = "https://www.google.com/search?q=" + urllib.parse.quote_plus(url)
            else:
                url = "https://" + url
        if not url.lower().startswith(("https://", "http://")):
            emit("E", "Use a web address beginning with http or https.")
            return
        emit("L", "Loading page")
        send("Page.navigate", url=url)

    def command(line):
        nonlocal capture_id, next_capture
        action, _, value = line.partition(" ")
        if action == "go":
            navigate(value.strip())
        elif action == "reload":
            send("Page.reload")
        elif action in ("back", "forward"):
            send("Runtime.evaluate", expression=f"history.{action}()")
        elif action == "click":
            x, y = map(int, value.split())
            send("Input.dispatchMouseEvent", type="mouseMoved", x=x, y=y)
            for kind in ("mousePressed", "mouseReleased"):
                send("Input.dispatchMouseEvent", type=kind, button="left", clickCount=1, x=x, y=y)
        elif action == "scroll":
            send("Input.dispatchMouseEvent", type="mouseWheel", x=430, y=240, deltaX=0, deltaY=int(value))
        elif action == "key":
            key(int(value))
        elif action == "view" and time.monotonic() >= next_capture:
            if capture_id:
                queue.pop(capture_id, None)
            next_capture = time.monotonic()+8
            send("Page.captureScreenshot", format="png", optimizeForSpeed=True)
            capture_id = seq

    send("Target.getTargets")
    while True:
        if session and "Page.enable" not in queue.values() and "Emulation.setDeviceMetricsOverride" not in queue.values():
            while b"\n" in pending:
                line, pending = pending.split(b"\n", 1)
                command(line.decode("ascii", "replace"))
        ready, _, _ = select.select([rx, worker], [], [])
        if worker in ready:
            block = worker.recv(4096)
            if not block:
                return
            pending += block
        if rx not in ready:
            continue
        block = os.read(rx, 131072)
        if not block:
            raise RuntimeError("Chromium exited")
        data.extend(block)
        if b"\0" not in block:
            continue
        while b"\0" in data:
            end = data.index(0)
            msg = json.loads(data[:end])
            del data[:end+1]
            method = queue.pop(msg.get("id"), None)
            event = msg.get("method")
            answer = msg.get("result", {})
            params = msg.get("params", {})
            if method == "Target.getTargets":
                target = next(t for t in answer["targetInfos"] if t["type"] == "page")
                send("Target.attachToTarget", targetId=target["targetId"], flatten=True)
            elif method == "Target.attachToTarget":
                session = answer["sessionId"]
                send("Page.enable")
                send("Emulation.setDeviceMetricsOverride", width=864, height=460,
                     deviceScaleFactor=1, mobile=False)
                send("Browser.setDownloadBehavior", behavior="allow",
                     downloadPath="/home/aether/Downloads", eventsEnabled=True)
            elif method == "Page.navigate" and answer.get("errorText"):
                emit("E", answer["errorText"])
            elif event == "Browser.downloadProgress" and params["state"] in ("completed", "canceled"):
                emit("L", "Download " + params["state"])
            elif event == "Page.windowOpen":
                navigate(params["url"])
            elif event in ("Page.frameNavigated", "Page.navigatedWithinDocument"):
                nav = params.get("frame", params)
                url = nav.get("url", "")
                if event == "Page.frameNavigated" and not nav.get("parentId"):
                    main_frame = nav.get("id")
                    frame = None
                    queue.pop(capture_id, None)
                    capture_id = 0
                    next_capture = time.monotonic() + 3
                    if url.startswith(("http://", "https://")):
                        emit("U", url[:470])
                elif event == "Page.navigatedWithinDocument" and nav.get("frameId") == main_frame:
                    if url.startswith(("http://", "https://")):
                        emit("A", url[:470])
            elif event == "Page.domContentEventFired":
                next_capture = time.monotonic()
            elif event == "Page.loadEventFired":
                emit("L", "Page loaded")
                if not capture_id:
                    next_capture = 0
                command("view")
            elif method == "Page.captureScreenshot":
                next_capture = capture_id = 0
                if "data" not in answer:
                    continue
                image = Image.open(io.BytesIO(base64.b64decode(answer["data"])))
                if image.size != (864, 460):
                    continue
                pixels = image.convert("RGB").tobytes("raw", "BGRX")
                if pixels == frame:
                    continue
                frame = pixels
                count = lz4.LZ4_compress_default(pixels, compressed, size, len(compressed))
                if count:
                    emit("B", compressed.raw[:count])
