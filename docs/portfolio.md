# AetherOS portfolio notes

## Résumé bullets

- Built an x86-64 capability microkernel in freestanding C++20 and NASM with per-CPU preemptive scheduling and Ring 3 IPC averaging 1.15 µs per 64-byte round trip over one million iterations on QEMU/KVM.
- Implemented copy-on-write checkpoints with a median latency of 34.58 µs for a 4 MiB working set on KVM. Verified crash recovery by restoring a WebAssembly counter and comparing the resulting application pixels.
- Reduced median dock rendering time from 7.24 ms to 0.60 ms and full redraw time from 30.52 ms to 15.80 ms on QEMU/TCG by caching desktop layers and limiting redraws to changed regions. [Measurement details](benchmarks/README.md#desktop-rendering-and-input)
- Isolated VirtIO block, VirtIO serial and PS/2 services in separate address spaces. Automated fault injection, restart and functional checks in headless QEMU using GitHub Actions.

The [benchmark notebook](benchmarks/README.md) ties the numbers to a specific revision and host. The [two-minute recording](media/aetheros.mp4) shows the demo without requiring a compiler.

## Live walkthrough

| Time | Action | What to point out |
| --- | --- | --- |
| 0–20 s | Open Apps, write a note and use Calculator on desk 02 | The guest handles keyboard and pointer input. Notes saves through the guest filesystem. |
| 20–42 s | Open Kernel, Processes, IPC Flow and Drivers | The compositor samples live kernel counters. Each driver has its own address space. |
| 42–60 s | Filter processes in AetherShell, run `fault disk`, then `run` | A successful read proves the replacement driver can do work. |
| 60–90 s | Confirm a snapshot, increment, open Time Travel and restore a checkpoint | The runtime repaints the Julia set from the restored counter. A crash restores the earlier snapshot. |
| 90–120 s | Search for memory, confirm an intent, then change the wallpaper | Shell history stays live through rollback. Settings changes the running desktop. |

For a live [workspace demo](workspace.md), create a text file in Files, read it in Bash, then open Browser. Explain how the Linux companion provides the filesystem and browser engine while the AetherOS compositor owns the windows and input.

For the optional model demonstration, start with `AETHER_MODEL=llama3.1:latest make desktop` and enter `intent how much RAM is available right now?`. This requires a running local Ollama instance with the named model. AetherShell checks the returned plan before displaying the confirmation prompt.
