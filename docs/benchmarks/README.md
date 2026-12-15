# Benchmark notebook

**Recorded build** `0d422c8` on an Intel Core i5-12450H host with Clang 21 and QEMU 10.2.1. The q35 guest used **TCG software emulation**, two virtual CPUs, 256 MiB RAM, OVMF and a 1280 by 800 framebuffer. These are measurements from one machine. The KVM targets need a separate run on a host exposing `/dev/kvm`.

## Reproduce

Run `make bench` from the repository root. It writes fresh CSV files and two charts to `build/`. For hardware acceleration run `AETHER_ACCEL=kvm make bench` on a KVM-enabled x86-64 host. Keep the acceleration mode and guest configuration with any results. The guest estimates its TSC frequency using the PIT. Reported ticks are TSC units, which need not match physical CPU cycles.

## Memory

![Copy-on-write and eager clone comparison](memory.svg)

Each sample starts with fresh, writable private pages. A copy-on-write clone allocates private page tables and retains shared pages. The eager clone allocates and copies every data page. The measured interval excludes population and destruction. The source is inactive, so this measures address-space cloning independently of process suspension and register capture. The median for a 4 MiB COW clone was **374,863 TSC ticks**, about **150 µs**. The eager copy took **16,968,462 ticks**, about **6.80 ms**. The separate rollback test exercises a hardware write fault and checks the free-frame count.

[Raw memory samples](memory.csv) include all five trials per size. Their spread reflects scheduling and emulation noise.

### Live process checkpoint

The separate [checkpoint samples](checkpoint.csv) time the Ring 3 checkpoint syscall with a 4 MiB private working set **in addition to** the application ELF, stack and shared ring. Each iteration dirties every working-set page, brackets the syscall with fenced TSC reads, changes one page and the stack, then checks both after rewind. This includes register capture, FPU state, page-table duplication and reloading the active root. The timer excludes preparation and restore. The median was **189.25 µs** across five runs. The first trial took about 568 µs, so the 500 µs target held for the median and four of the five samples.

## Interprocess communication

![Round-trip measurements by transport and payload size](ipc.svg)

| Payload | Completed round trips | Mean TSC ticks per round | Approximate guest time |
| --- | ---: | ---: | ---: |
| 64 bytes in registers | 1,000,000 | 58,442 | 23.43 µs |
| 4 KiB through a shared ring | 1,024 | 84,114 | 33.72 µs |

The [IPC sample](ipc.csv) includes both tasks, payload validation and scheduler overhead. The shared-ring measurement includes notification rendezvous and initial mapping. It uses a different payload and is not a direct speedup comparison. The 2.5 µs IPC target remains unverified on KVM.

## Compositor

The cursor moved one pixel per iteration over a cached desktop at steady state. The first pass recomposed and copied the entire surface. The second restored and presented just the old and new cursor regions. Both paths use the same cached wallpaper and panels. Each pass collected 120 samples. Timing includes rendering and framebuffer writes and excludes display synchronization.

| Cursor workload | p50 | p95 | p99 |
| --- | ---: | ---: | ---: |
| Full redraw | 7.905 ms | 8.516 ms | 10.319 ms |
| Dirty rectangles | 0.011 ms | 0.011 ms | 0.017 ms |

[Frame samples](frames.csv) describe that workload only. The compositor requests ticks at 60 Hz. These render times alone do not establish sustained frame delivery under all workloads.

## Boot and recovery

The [desktop run](desktop.csv) took **3.935 s** from host launch through firmware and the first completed desktop presentation. The 1.5 s boot target was missed in TCG. The guest measured **4.891 ms** between beginning the replacement of a faulted disk process and preparing its new register frame. Device negotiation and the first successful read occur later. The interactive integration test checks that the restarted driver can subsequently reload the module.
