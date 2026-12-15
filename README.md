# AetherOS

AetherOS is an experimental x86-64 operating system written in freestanding C++20 and NASM. The long-term goal is a capability-based microkernel with isolated drivers, copy-on-write process snapshots and a WebAssembly userspace.

Run **`make desktop`** for the graphical interface or **`make run`** for a serial session. In [AetherShell](docs/desktop.md), try `snapshot`, `increment`, then `crash` to see a Ring 3 runtime recover from a saved checkpoint.

## Run in QEMU

On an x86-64 machine with Docker, run this from the repository root.

```sh
docker build -t aetheros . && docker run --rm -it --network none aetheros
```

The first build downloads the toolchain and a checksum-pinned Limine archive. The guest runs with 256 MiB of RAM and no network device. A successful boot looks like this, with memory and addresses varying by machine.

```text
AetherOS | x86_64
[boot] UEFI64 HHDM=0xffff800000000000 usable_MiB=248
[cpu] GDT TSS IDT=256
[mm] W^X NX WP SMEP SMAP
[acpi] MADT ioapics=1 lapic=0x00000000fee00000
[smp] CPUs online=2
[timer] LAPIC ticks=3
[ready] bootstrap CPU online
[driver] VirtIO block online
[vfs] mounted /disk FAT32 and /ram RamFS
[wasm] missing import capability denied
Hello from WebAssembly on AetherOS!
[desktop] ready
```

Type `help` in the serial console after startup. Press **Ctrl+C** to stop QEMU.

### Native build on Ubuntu 24.04 or newer

```sh
sudo apt install binutils ca-certificates clang cmake gcc libc6-dev lld make nasm ninja-build ovmf python3 qemu-system-x86 qemu-system-gui xorriso
make run
```

| Command | Result |
| --- | --- |
| `make` | Build `build/kernel.elf` with debug symbols and the hybrid `build/aether.iso` |
| `make desktop` | Open the spatial desktop with keyboard and mouse input |
| `make run` | Start QEMU with OVMF and serial output in the terminal |
| `make test` | Boot integration guests, check diagnostics and symbolize fault traces |
| `make bench` | Measure snapshots and IPC, saving `build/memory.csv` and `build/ipc.csv` |
| `make debug` | Pause QEMU at reset with GDB listening on 127.0.0.1 port 1234 |
| `make clean` | Remove build outputs and the downloaded Limine source |

Software emulation works without KVM. To use hardware acceleration on a supported host, run `AETHER_ACCEL=kvm make run`. Set `OVMF_DIR` if the firmware directory containing `OVMF_CODE_4M.fd` and `OVMF_VARS_4M.fd` differs from `/usr/share/OVMF`.

To debug after `make debug`, use a second terminal.

```sh
gdb build/kernel.elf -ex 'target remote :1234' -ex 'hbreak kernel_main' -ex continue
```

## Verify the kernel

Run `make test` locally or `docker run --rm --network none aetheros make test` after building the image. Each test boots a fresh VM. The host checks both the serial log and QEMU exit status. An unexpected reset, hang or panic fails the suite.

| Guest | What the test checks |
| --- | --- |
| UEFI and BIOS | Firmware type, higher-half direct map, descriptor tables, ACPI discovery and at least three timer interrupts |
| Storage | Restart a faulted disk driver, check FAT32 and RamFS, then execute the compiled WASM demo |
| Userspace | SMP, preemption, capabilities, shared memory, IPC, rollback, NX and read-only code |
| Memory | Slab stress, COW write fault, snapshot rollback and frame accounting |
| Divide error | Executing integer division by zero enters vector 0 |
| Page fault | Reading an unmapped null page enters vector 14 with CR2 equal to zero |
| General protection | Loading an invalid data segment produces vector 13 and the expected selector error code |
| Double fault | A fault during exception delivery enters vector 8 on the dedicated IST1 stack |

Test images select a fault using the Limine command line. The normal ISO boots without a test argument. Kernel panic output includes saved registers and a bounded frame-pointer walk. The host resolves those addresses against the matching ELF with `addr2line`. See `build/UEFI64-page.log` for a complete example after a native test run.

## Architecture and next steps

[Why Limine and a higher-half kernel?](docs/decisions/001-boot.md)

- [Storage and runtime services](docs/services.md) describe the persistent disk, filesystem and WASM profile.
- [System calls](docs/syscalls.md) define the userspace ABI and [capability model](docs/decisions/003-capabilities.md).
- [Boot entry](kernel/arch/x86_64/entry.asm) establishes the bootstrap stack and provides 256 interrupt stubs.
- [Kernel initialization](kernel/main.cpp) checks Limine responses and reports usable memory.
- [Descriptor tables](kernel/arch/x86_64/interrupts.cpp) define kernel and user segments, a bootstrap TSS and the double-fault stack.
- [Interrupt controllers](kernel/arch/x86_64/apic.cpp) validate ACPI tables, mask legacy interrupts and calibrate the local APIC timer against the PIT.

The current target is QEMU q35 with two CPUs by default (set `AETHER_CPUS` to select 1–8), xAPIC and ACPI tables below 4 GiB. The input service owns the PS/2 lines and acknowledges delivery through a capability. VirtIO queues use polling. See [frame ownership and copy-on-write](docs/decisions/002-memory.md) for address-space and allocator invariants.

## License

AetherOS uses the [MIT license](LICENSE). The ISO includes Limine's separate license in `/boot/limine/LICENSE`.
