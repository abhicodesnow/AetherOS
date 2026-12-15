"""Opt-in live test using an installed model and a disposable guest."""
import os
from session import Guest


def check():
    model = os.getenv("AETHER_MODEL")
    if not model:
        raise SystemExit("Set AETHER_MODEL to the name of an installed local Ollama model.")
    guest = Guest(model=model)
    try:
        guest.connect()
        guest.serial("intent how much RAM is available right now?", "Preview  memory", timeout=55)
        guest.serial("yes", "frames   ")
        print("PASS local model preview and confirmed guest memory query")
    finally:
        guest.close()


if __name__ == "__main__":
    check()
