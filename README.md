# AetherOS

AetherOS is an experimental **x86-64 capability microkernel** written in freestanding C++20 and NASM. Its desktop lets you watch IPC, crash a userspace driver, and rewind an application while the rest of the system keeps running.

![AetherOS in QEMU showing live telemetry, a driver restart and application rollback](docs/media/tour.gif)

[Desktop screenshot](docs/media/desktop.png) · [Two-minute QEMU recording](docs/media/aetheros.mp4) · [Architecture](docs/architecture.md) · [Benchmark data](docs/benchmarks/README.md) · [Desktop guide](docs/desktop.md)

## Run the desktop

On x86-64 Ubuntu 24.04 or newer, install the build and emulation tools, then launch from the project root.

```sh
sudo apt install binutils ca-certificates clang cmake cpio e2fsprogs gcc libc6-dev lld make nasm ninja-build ffmpeg ovmf python3 qemu-system-x86 qemu-system-gui xorriso
make desktop
```

**Files, Bash and Browser** share a [Linux workspace](docs/workspace.md) behind native AetherOS windows. The first graphical boot needs internet access and several minutes to install Alpine, GNU Bash and Chromium. Later boots reuse the 6 GiB sparse ext4 volume. For an offline desktop, build with `make` and run `python3 tools/qemu.py --desktop --no-workspace`.

A prebuilt bundle is available as **aetheros-x86_64** on successful [Boot workflow runs](https://github.com/abhicodesnow/AetherOS/actions/workflows/boot.yml). Unzip the artifact, extract `AetherOS-x86_64.tar.gz`, and run the following from the extracted directory. Install Python 3.10+, QEMU with GTK, OVMF, cpio and e2fsprogs. The workspace downloads separately on first launch.

```sh
sha256sum -c SHA256SUMS
python3 tools/qemu.py --desktop
```

For a terminal session, use `make run` or build and launch with Docker in one command.

```sh
docker build -t aetheros . && docker run --rm -it --network none aetheros
```

The initial build fetches checksum-pinned Limine and stb_truetype sources. The launcher boots the native q35 guest with OVMF, two CPUs, 256 MiB of RAM and no network adapter. The first launch copies a FAT32 volume to `state/aether.img`. Use `python3 tools/qemu.py --disposable` for a temporary disk. Docker with `--rm` discards the guest disk on exit. Press **Ctrl+C** in the terminal to stop QEMU.

## Explore the desktop

Click a shortcut or open **Apps** for all fourteen apps. The compass opens the same library from the dock. The other two groups hold everyday apps and system tools. Click the active app to minimize it or **Desktop** to minimize the windows on this desk.

Switch desks with **01**, **02** and **03** at the top, or press **Super + 1**, **2** or **3**. Hold Shift as well to move the active window with you. **Super + Space** searches apps and shell commands. **Super + Tab** shows previews of your open windows, including minimized apps.

Click the clock, calendar strip or CPU and RAM meters on the right to open the related app. Save a WebAssembly checkpoint with **+** on the Time Travel widget. Use the sliders in the menu bar to change the wallpaper, enable dark mode or hide the widgets. Open [Settings](docs/desktop.md#make-the-desktop-yours) for six wallpapers, pointer size, dock previews and clock options. On slower machines, enable **Preferences → Reduce motion**. Your choices are saved on the guest disk.

| Everyday apps | System apps |
| --- | --- |
| **Notes** saves a notebook on the guest disk | **Terminal** has Bash and AetherShell tabs |
| **Calculator** accepts mouse and keyboard input | **Kernel** graphs CPU load and physical memory |
| **Sketch** has a color palette, three brush sizes and undo | **Processes** filters live services by CPU |
| **Clock** shows local time and a stopwatch | **IPC Flow** shows transfers between services |
| **Calendar** browses months and highlights today | **Time Travel** restores WebAssembly checkpoints |
| **Settings** controls themes, widgets, motion and shortcuts | **Drivers** tests service recovery with confirmation |

Open **Files** to create and edit files, browse directories or copy and move items. In **Terminal → Bash**, try `python3 --version`, `apt install jq` and `jq --version`. Common [apt and snap commands](docs/workspace.md#install-packages) use Alpine repositories. Open **Browser** and enter a URL to browse live pages. [See the workspace guide](docs/workspace.md) for shortcuts, networking and storage.

## Try a recovery

For a quick demo, open [**Time Travel**](docs/desktop.md#time-travel), click **Snapshot**, then **Increment**. Watch the image change. Click **Test crash** to see the kernel recover the WebAssembly demo with its original image and counter.

To explore the same recovery from the shell and test a driver restart, follow these steps.

1. Open **Terminal → AetherShell** and type `ps | where cpu=0 | sort pid`. The pipeline filters structured task records. **F12** toggles **Kernel**.
2. Run `fault disk`. Watch the recovery banner, then type `run` to read and execute the module through the replacement driver.
3. Enter `intent take a snapshot`. Check the preview, then type `yes`. This phrase works offline. The optional [local model bridge](docs/desktop.md#intents) accepts only a small set of commands.
4. Press **Tab** and click **Increment**. The runtime draws a new Julia set into shared memory. Click **Rewind** to restore the prior image.
5. Return to the terminal and enter `snapshot`, `increment`, then `crash` on separate lines. The kernel restores the saved registers and private pages. The terminal history survives.

## How it works

| Layer | Implementation |
| --- | --- |
| Boot and CPU | [Limine handoff](kernel/main.cpp), per-core GDT and TSS, exception stacks, ACPI, local APIC timers and I/O APIC routing |
| Memory | [Four-level paging](kernel/mm/space.cpp), frame reference counts, slab allocation, W^X and copy-on-write checkpoints |
| Scheduling | [Per-core priority queues](kernel/sched/scheduler.cpp), timer preemption, isolated ELF mappings and SYSCALL/SYSRET |
| Communication | [Capability tables](kernel/cap/space.hpp), attenuated grants, revocation, [64-byte register messages](kernel/ipc/endpoint.hpp) and shared rings |
| Services | [Ring 3 drivers](servers), RamFS, FAT32 and a [bounded WebAssembly interpreter](userspace/wasm/interpreter.cpp) with an explicit console import |
| Desktop | [Software compositor](servers/compositor), overlapping and snapped windows, shared surfaces and [AetherShell](userspace/shell.cpp) |

Read [From reset to rollback](docs/architecture.md) for the design tradeoffs, [the syscall ABI](docs/syscalls.md) for the interface, and [verification coverage](docs/verification.md) for the supported scope.

## QEMU/KVM baseline before the desktop redesign

| Workload | Result |
| --- | ---: |
| 64-byte register IPC, mean of 1,000,000 round trips | 1.15 µs |
| Live checkpoint with 4 MiB of private data, median of five trials | 34.58 µs |
| Cursor presentation with frame pacing, 120 frames | 59.93 FPS |
| Cold boot to desktop with UEFI | 2.159 s |
| Cold boot to desktop with BIOS | 0.810 s |

The default UEFI path missed the 1.5 s target. The first kernel message arrived at 1.842 s. The [benchmark notebook](docs/benchmarks/README.md) records the hardware, revision, raw samples, TCG comparison and timing boundaries.

## Test and measure

| Command | Output |
| --- | --- |
| `make` | Hybrid BIOS/UEFI ISO, seed disk and kernel and userspace ELF files in `build/` |
| `make test` | Host tests, guest boot and exception tests, disk recovery and automated desktop sessions |
| `make test-workspace` | Networked install, ext4, Bash, packages, Nano and a JavaScript page in Chromium |
| `make bench` | Memory, checkpoint, IPC, frame and boot CSVs plus two SVG charts |
| `make demo` | Record a disposable guest into `docs/media/` using FFmpeg |
| `make package` | ISO, disk, launcher, symbols, documentation and checksums in `build/AetherOS-x86_64.tar.gz` |
| `make debug` | Pause at reset and listen for GDB on loopback port 1234 |

For a containerized test run, use `docker run --rm --network none aetheros make test`. A failed exit code, unexpected guest reset, timeout or missing serial assertion fails the suite. The deliberate kernel faults produce register dumps and backtraces resolved with `addr2line`. To attach after `make debug`, run the following in another terminal.

```sh
gdb build/kernel.elf -ex 'target remote :1234' -ex 'hbreak kernel_main' -ex continue
```

Set `AETHER_CPUS` to 1–8 or `OVMF_DIR` to the directory containing the 4 MiB firmware pair. The graphical launcher uses KVM when it can read and write `/dev/kvm`. Otherwise it uses TCG. Set `AETHER_ACCEL=tcg make desktop` to force software emulation for the native guest. Headless tests and benchmarks still default to TCG. Use `AETHER_ACCEL=kvm make bench` for hardware-accelerated measurements.

## Scope

The reference platform is QEMU q35 with xAPIC and legacy VirtIO PCI devices. The standalone ISO runs the embedded application from RAM. The bundled launcher adds persistent storage and the intent channel. The FAT32 and WASM profiles are [intentionally limited](docs/services.md). Checkpoints cover process-private state. Device writes and shared buffers remain live. DMA drivers require trust because the kernel lacks an IOMMU. Physical hardware support is unverified.

## License

AetherOS uses the [MIT license](LICENSE). The ISO includes Limine's license at `/boot/limine/LICENSE`. The [Space Grotesk](assets/SpaceGrotesk-OFL.txt) and [JetBrains Mono](assets/JetBrainsMono-OFL.txt) font licenses are bundled separately.
