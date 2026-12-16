# AetherOS benchmark notebook

Both runs use revision `c292bf0`, QEMU q35, two vCPUs, 256 MiB of guest RAM and a 1280 by 800 framebuffer. The KVM run used a [private hosted runner](https://github.com/abhicodesnow/AetherOS/actions/runs/49629444003) with an Intel Xeon Platinum 8370C, Ubuntu Clang 18 and QEMU 8.2.2. The local TCG run used an Intel Core i5-12450H with Clang 21 and QEMU 10.2.1. The hosts differ, so the columns describe separate runs. Their ratio cannot isolate the benefit of KVM.

| Measurement | KVM | TCG |
| --- | ---: | ---: |
| UEFI to kernel serial banner | 1,842 ms | 1,804 ms |
| UEFI to shell prompt | 1,899 ms | 2,038 ms |
| UEFI to first desktop | 2,159 ms | 3,672 ms |
| BIOS to first desktop | 810 ms | 1,541 ms |
| Disk process reload | 0.163 ms | 3.222 ms |
| Paced cursor presentation | 59.93 FPS | 59.78 FPS |
| 64 B register IPC, mean | 1.15 µs | 18.26 µs |
| 4 KiB shared ring, mean | 4.00 µs | 24.22 µs |
| 4 MiB live checkpoint, median | 34.58 µs | 182.94 µs |
| 4 MiB live checkpoint, slowest | 49.55 µs | 494.03 µs |
| 4 MiB inactive COW clone, median | 26.67 µs | 121.11 µs |
| 4 MiB eager clone, median | 1,057.27 µs | 5,618.44 µs |

The **1.5 s cold-boot target** was met with SeaBIOS and missed with the default UEFI path. On the KVM runner the UEFI guest reached its first kernel message after 1.842 s. The shell followed 57 ms later. The register round trip met the 2.5 µs target. All five live checkpoint samples on each machine took under 500 µs.

## Reproduce

Use `make bench` for software emulation or `AETHER_ACCEL=kvm make bench` with access to `/dev/kvm`. The harness writes seven CSVs and two charts to `build/`. Each guest calibrates the timestamp counter against a PIT interval. To convert a sample to microseconds, multiply TSC ticks by 1,000 and divide by the corresponding `tsc_per_ms`. The historical CSV field names use “cycles” for TSC ticks.

## Memory

![KVM address-space clone times](kvm/memory.svg)

Each sample starts with a new address space and private writable pages. Copy-on-write clones allocate page tables and retain data frames. Eager copies duplicate all the pages. The measured intervals exclude population and teardown. This test isolates page-table work on an inactive address space. The independent memory test forces a write fault and checks the free-frame count after rollback.

The **live checkpoint** starts inside a Ring 3 process with 4 MiB of private writable data in addition to its executable, stack and shared ring. Each trial touches every data page, times the checkpoint syscall with fenced TSC reads, modifies a data page and the stack, then checks both after rewind. The timing includes register capture, FPU state, copying the page tables and flushing writable translations. The reported median covers five trials.

## IPC

![KVM IPC round trips](kvm/ipc.svg)

The register workload validates all eight payload words on each of 1,000,000 round trips. The shared-ring workload moves a 4 KiB block each way over 1,024 round trips and checks the first and last words. Its measurement includes initial mapping and synchronous notifications. The message sizes and validation work differ.

## Compositor

| Accelerator and workload | p50 | p95 | p99 |
| --- | ---: | ---: | ---: |
| KVM full redraw | 953.536 µs | 1,020.749 µs | 1,253.390 µs |
| KVM dirty regions | 0.978 µs | 1.568 µs | 1.936 µs |
| TCG full redraw | 7,958.618 µs | 8,428.727 µs | 8,874.898 µs |
| TCG dirty regions | 11.599 µs | 11.743 µs | 14.847 µs |

The first pass moves the cursor one pixel per iteration and redraws the complete cached scene. The second restores and copies just the old and new cursor regions. Both passes include rendering and framebuffer writes, exclude display synchronization and use 120 samples each. The CSVs give nanoseconds. The paced pass separately includes a frame wait after each of 120 cursor updates. Other animations and device loads can produce different frame rates.

### Interactive desktop update

The [six local runs](desktop-motion.csv) compare the desktop at `053c9ad` with timing instrumentation added and the version with cached drag and dock layers. Both used QEMU/TCG on the same host with two vCPUs, 256 MiB and a 1280 by 800 framebuffer. Each column gives the median of the three per-boot percentiles. The CSV includes run order and all per-boot results.

| Interaction | Previous p50 | Updated p50 | Previous p95 | Updated p95 |
| --- | ---: | ---: | ---: | ---: |
| Drag Terminal | 22.26 ms | 4.17 ms | 24.89 ms | 4.40 ms |
| Cross the dock | 22.32 ms | 3.93 ms | 24.92 ms | 4.45 ms |

Each boot ran `ps` followed by `bench frames`. The compositor injects 120 pointer movements per interaction, reversing direction every 30 steps. The window moves five pixels horizontally and two vertically per step. The dock sweep moves 13 pixels horizontally. The measured interval includes dispatch, drawing and presentation to the framebuffer. It excludes the initial press, cache setup, release, frame waits and the host display loop. These results measure steady movement. Host load, window contents and hardware acceleration affect the numbers.

Run `make bench` to produce `build/motion.csv` with the same interaction probes in the standard benchmark guest, which runs a disk recovery first. The existing `frames.csv` measures the separate cursor-only and full redraw passes.

## Desktop rendering and input

The [per-boot timings](desktop-rendering.csv) compare revision `0c7d20a` with the compositor update that introduced the six-wallpaper gallery. The comparison uses one baseline boot and three updated boots on an Intel Core i5-12450H with QEMU 10.2.1, TCG, two vCPUs, 256 MiB RAM and a 1280 × 800 framebuffer. The updated columns report the median of the three per-boot percentiles.

| Interaction | Baseline p50 | Updated p50 | Baseline p95 | Updated p95 |
| --- | ---: | ---: | ---: | ---: |
| Drag Terminal | 6.96 ms | 5.21 ms | 7.45 ms | 5.55 ms |
| Cross the dock | 7.24 ms | 0.60 ms | 8.05 ms | 1.35 ms |
| Full redraw | 30.52 ms | 15.80 ms | 32.45 ms | 15.99 ms |
| Cursor only | 14.15 µs | 14.13 µs | 14.58 µs | 14.86 µs |

Run `ps`, wait for Terminal to settle, then run `bench frames` in AetherShell. Each workload records 120 samples. The headless tests used private pipes for QEMU control and the intent channel. These measurements include guest rendering and framebuffer writes. They exclude display synchronization, GTK, the Linux companion and end-to-end input latency. The separate paced cursor test completed 120 frames in about 2.01 seconds on each boot.

The compositor reuses translucent shelves, repaints individual dock icons, restores exposed strips during window drags and reuses widget artwork between clock samples. Bash and Nano forward changed rows for partial repaints. The guest terminal schedules pending output against a 60 Hz deadline.

## Boot and recovery

The host starts its timer before launching the Python QEMU runner. Cold boot includes creating disposable state, firmware, Limine, kernel setup, service startup and the completed desktop transition. The first kernel and shell markers show how much time elapsed before each stage. The host polls serial output at 5 ms intervals. Each firmware figure is a single launch.

The disk reload measurement starts during exception handling and ends when the new task context is ready. Device negotiation and the next read come later. The interactive test verifies the replacement driver can load the application.

## Raw data

| Mode | Memory | Process | Messages | Renderer | Firmware |
| --- | --- | --- | --- | --- | --- |
| KVM | [Clones](kvm/memory.csv) | [Checkpoints](kvm/checkpoint.csv) | [IPC](kvm/ipc.csv) | [Frames](kvm/frames.csv) | [UEFI and recovery](kvm/desktop.csv) · [BIOS](kvm/bios.csv) |
| TCG | [Clones](tcg/memory.csv) | [Checkpoints](tcg/checkpoint.csv) | [IPC](tcg/ipc.csv) | [Frames](tcg/frames.csv) | [UEFI and recovery](tcg/desktop.csv) · [BIOS](tcg/bios.csv) |
