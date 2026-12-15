# AetherOS portfolio notes

## Résumé bullets

- Built an x86-64 capability microkernel in freestanding C++20 and NASM with per-CPU preemptive scheduling and Ring 3 IPC averaging 1.15 µs per 64-byte round trip over one million iterations on QEMU/KVM.
- Implemented copy-on-write checkpoints with a median latency of 34.58 µs for a 4 MiB working set on KVM. Verified crash recovery by restoring a WebAssembly counter and comparing the resulting application pixels.
- Isolated VirtIO block, VirtIO serial and PS/2 services in separate address spaces. Automated fault injection, restart and functional checks in headless QEMU using GitHub Actions.

The [benchmark notebook](benchmarks/README.md) ties the numbers to a specific revision and host. The [two-minute recording](media/aetheros.mp4) shows the demo without requiring a compiler.

## Live walkthrough

| Time | Action | What to point out |
| --- | --- | --- |
| 0–20 s | Run `ps \| where cpu=0 \| sort pid` and toggle F12 | Each driver has its own address space. The compositor runs on another CPU in the default guest. |
| 20–40 s | Run `fault disk`, wait for the banner, then `run` | The filesystem endpoint survives the driver restart. A successful read proves the new driver can do work. |
| 40–60 s | Enter `intent take a snapshot` and confirm | This phrase is handled offline. Show the proposed command before typing `yes`. |
| 60–90 s | Switch workspaces, click Increment and Rewind | The module changes a value in linear memory. Its native host repaints the Julia set from the restored value. |
| 90–120 s | Run `snapshot`, `increment` and `crash` | Private process state rolls back while the shell history and external device state stay live. |

For the optional model demonstration, start with `AETHER_MODEL=llama3.1:latest make desktop` and enter `intent how much RAM is available right now?`. This requires a running local Ollama instance with the named model. AetherShell checks the returned plan before displaying the confirmation prompt.
