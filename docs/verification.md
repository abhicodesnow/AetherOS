# AetherOS verification guide

The reference guest uses q35, xAPIC, two x86-64 CPUs, 256 MiB RAM and the OVMF 4 MiB firmware pair. Run `make test` before `make bench`. Both use disposable test volumes. The fault guests deliberately enter the kernel panic path. Their exit code and expected exception trace must agree.

## Functional coverage

| Requirements | Implementation | Evidence |
| --- | --- | --- |
| FR-01–04 | Limine higher-half entry, per-CPU TSS and GDT, 256 IDT gates, MADT, local and I/O APIC | [Boot guests](../tests/boot.py) check UEFI and BIOS, SMP startup, timers and four symbolized exception traces. The desktop test checks PS/2 IRQ acknowledgment. |
| FR-05–08 | Bitmap frame allocator, four-level paging, slab pools, W^X and COW | [Memory self-test](../kernel/mm/selftest.cpp) checks 100,000 slab objects, frame balance, a real write fault, rollback and user copy boundaries. |
| FR-09–11 | Per-CPU priority scheduling, ticket locks, register IPC and shared rings | [Client and server](../userspace/init.cpp) check preemption, secondary CPU execution, all eight register words and two ends of a shared block. The benchmark runs one million register round trips. |
| FR-12–14 | Per-process handles, rights attenuation, transfer and epoch revocation | [Host tests](../tests/core.cpp) exercise stale handles, capacity and wraparound. The guest rejects invalid grants and verifies a received handle after revocation. |
| FR-15–16 | Ring 3 VirtIO block and serial drivers, PS/2, RamFS and FAT32 | The storage guest injects a null access before queue setup, writes and replaces files, checks invalid paths and runs a disk module. [Desktop tests](../tests/session.py) independently restart active services and check subsequent operations. |
| FR-17–18 | Double buffering, font atlas, damage regions, movable app windows, Kernel and snapshot timeline | The desktop test captures framebuffer samples, toggles Kernel, and checks that a mouse-driven rewind reproduces application pixels. Frame profiling compares cursor workloads. |
| FR-19 | WASM interpreter with one injected console import | [Host corpus](../tests/wasm.cpp) covers malformed and truncated modules. The guest checks denial before granting the import. |
| FR-20 | Process record pipelines and confirmed intent plans | The desktop test exercises filtering, counting, keyboard entry, preview, cancellation, confirmation and rejection. [Bridge tests](../tests/intent_bridge.py) mock the Ollama endpoint and reject malformed or unlisted responses. |

The [interactive suite](../tests/session.py) also drives the QEMU mouse and keyboard through the launcher, window dragging, maximize and restore, side snapping, arithmetic, painting, undo, wallpaper changes, stopwatch controls, calendar navigation, driver fault confirmation, IPC reload, widgets, the window overview and Alt+Tab. It checks that an exact command outranks a partial app name and that arrow keys wrap through the available results. It checks the saved wallpaper and theme after restarting the guest. During a drag it checks the exposed wallpaper and compares the moving window against the settled repaint. A separate sequence transfers a calculator to a different desk and saves, changes and restores the runtime through the desktop checkpoint controls. A fifth checkpoint must refresh the visible timestamps and leave the second saved state as the oldest one available for restore. It compares a rendered note across two boots with the same temporary disk, then edits the note to check that the text region actually changes.

## How to interpret results

Performance evidence and limitations accompany the [raw benchmark files](benchmarks/README.md). The 60 Hz timer sets the desktop presentation cadence. The renderer skips unchanged frames. A separate paced test presents 120 cursor positions with one frame wait each. A cursor microbenchmark cannot establish a sustained frame rate during all animations or a particular host CPU idle percentage.

The recovery tests check a 100 ms upper bound for reloading each tested task and separately verify useful work after dispatch. They do not model power loss or arbitrary device corruption. The isolation guests deliberately write to code, jump to the stack and access a null page. The kernel enables SMEP and SMAP when the virtual CPU offers them. The native and container builds use Clang with `-Wall -Wextra -Werror` for freestanding C++ code.

## Deliberate limits

- Tasks are pinned. Synchronous endpoints pair tasks on one CPU. Shared memory carries frames between cores. Task slots and capability spaces are bounded.
- The scheduler uses static task slots. The slab allocator is available to the kernel and exercised by its own stress test.
- The fourteen application interfaces share the compositor process. Notes and appearance preferences persist across boots with a writable disk. The compositor samples kernel counters through the metrics syscall. Font coverage is rasterized at build time for the bundled fonts. The Julia set is rendered by the native runtime, using a counter stored in the interpreted module’s linear memory.
- Shared session services trust each other. Checkpoint recovery covers private pages and registers. Opening a checkpoint does not reverse shared-memory effects, restore revoked permissions or roll back disk writes.
- The optional local model receives explicit intent requests only. The default tests use offline phrases and a simulated HTTP response. The optional [live model test](../tests/model.py) also passed using local Llama 3.1. No model weights are included.
- The [service profiles](services.md) describe the supported FAT32 layout and WASM instruction subset. Physical hardware, arbitrary WASI binaries and general-purpose disk volumes are outside the verified configuration.

## Linux workspace

The [workspace guide](workspace.md) covers the separate Linux VM used by Bash, Files and Browser. The native ISO and offline tests remain independent of Linux. The optional [workspace test](../tests/workspace_session.py) installs packages, edits a file with Nano, exercises a Bash pipeline, checks the edited file and browser download after shutdown and compares rendered pixels before and after a JavaScript click.
