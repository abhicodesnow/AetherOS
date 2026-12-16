#!/usr/bin/python3 -I
"""Translate common package requests to the workspace's real Alpine manager."""
import os
import re
import sys

# Keep the names here in sync with the Alpine branch used by workspace.py.
ALIASES = {
    "python": "python3", "python-is-python3": "python3", "python3-venv": "python3",
    "python-dev": "python3-dev", "python3-tk": "python3-tkinter", "pip": "py3-pip", "pip3": "py3-pip",
    "python-pip": "py3-pip", "python3-pip": "py3-pip", "python3-bs4": "py3-beautifulsoup4",
    "python3-pil": "py3-pillow", "virtualenv": "py3-virtualenv",
    "node": "nodejs", "golang": "go", "golang-go": "go",
    "rustc": "rust", "build-essential": "build-base", "libc6-dev": "musl-dev",
    "pkg-config": "pkgconf", "libssl-dev": "openssl-dev",
    "libsqlite3-dev": "sqlite-dev", "zlib1g-dev": "zlib-dev", "sqlite3": "sqlite",
    "default-jdk": "openjdk21-jdk", "default-jre": "openjdk21-jre",
    "openjdk-17-jdk": "openjdk17-jdk", "openjdk-21-jdk": "openjdk21-jdk",
    "openssh-client": "openssh-client-default", "dnsutils": "bind-tools",
    "netcat": "netcat-openbsd", "procps": "procps-ng", "fd-find": "fd",
    "p7zip-full": "7zip", "php": "php84", "postgresql-client": "postgresql18-client",
}
PYTHON_LIBS = {"numpy", "scipy", "pandas", "requests", "matplotlib", "flask", "django",
               "pytest", "wheel", "setuptools", "virtualenv", "yaml", "cryptography", "aiohttp"}
APT = {"install": "add", "remove": "del", "update": "update", "upgrade": "upgrade",
       "search": "search", "show": "info", "list": "list"}
SNAP = {"install": "add", "remove": "del", "find": "search", "info": "info", "list": "list"}
MUTATING = {"add", "del", "update", "upgrade", "fix", "cache"}
HELP = """AetherOS uses Alpine packages. Common apt and snap commands translate to apk.
  apt update                       refresh available packages
  apt install python3-pip git jq   install command-line tools
  apt search editor                find packages
  apt list --installed             see what's installed
  apt remove jq                    remove a package
  snap install node                install Alpine's nodejs package
  python3 --version                Python is included
Use /sbin/apk for native APK syntax. Debian files and Snap Store apps need a different runtime."""


def package(name, native):
    lower = name.lower()
    if lower == "world":
        raise ValueError("'world' is APK's list of requested packages. Try 'python3 --version' or 'apt search python'.")
    if lower.startswith("python3-") and lower[8:] in PYTHON_LIBS:
        return "py3-" + lower[8:]
    if lower == "python3":
        return lower
    return ALIASES.get(lower, name if native else lower)


def translate(tool, args):
    """Return APK arguments. Pass advanced native APK expressions through intact."""
    if tool == "apk":
        if not args or args[0] not in ("add", "del") or any(
                not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9+_.-]*", arg) or arg.endswith(".apk")
                for arg in args[1:]):
            return args
        return [args[0], *(package(arg, True) for arg in args[1:])]

    snap = tool == "snap"
    if not snap:
        args = [arg for arg in args if arg not in ("-y", "--yes", "--assume-yes")]
    if not args or args[0] not in (SNAP if snap else APT):
        raise ValueError(HELP)
    operation = (SNAP if snap else APT)[args[0]]
    names = args[1:]
    if operation == "list":
        if names not in ([], ["--installed"]):
            raise ValueError("Try 'apt list --installed' or 'apt search NAME'.")
        return ["list", "--installed"] if snap or names else ["list"]
    if operation in ("update", "upgrade"):
        if names:
            raise ValueError(f"Use '{tool} {args[0]}' without additional arguments.")
        return [operation]
    if snap and operation == "add":
        names = [name for name in names if name != "--classic"]
    if not names:
        raise ValueError(f"Usage: {tool} {args[0]} PACKAGE ...")
    if any(not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9+_.-]*", name)
           or name.lower().endswith((".deb", ".snap", ".apk")) for name in names):
        raise ValueError("Use package names only. Run 'apt --help' for supported commands.")
    if operation == "search":
        return ["search", *names]
    return [operation, *dict.fromkeys(package(name, False) for name in names)]


def main(tool, args):
    if tool != "apk" and args in ([], ["help"], ["-h"], ["--help"]):
        print(HELP)
        return 0
    try:
        command = translate(tool, args)
    except ValueError as exc:
        print(exc, file=sys.stderr)
        return 2
    if tool != "apk" or command != args:
        # Some aliases (notably python3-venv) resolve to a shared runtime.
        if command[0] == "del" and {"python3", "bash", "doas", "py3-pillow", "chromium-headless-shell"} & set(command[1:]):
            print("This request would remove a workspace component. Keeping it installed.", file=sys.stderr)
            return 2
        source = "Alpine packages without Snap confinement" if tool == "snap" else "Alpine packages"
        print(f"AetherOS uses {source}. Running apk", *command, file=sys.stderr, flush=True)
    argv = ["/sbin/apk", *command]
    if command and command[0] in MUTATING and os.geteuid() != 0:
        argv.insert(0, "/usr/bin/doas")
    os.execv(argv[0], argv)


if __name__ == "__main__":
    sys.exit(main(os.path.basename(sys.argv[0]), sys.argv[1:]))
