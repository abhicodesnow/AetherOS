# AetherOS from reset to rollback

The fastest way to see the isolation boundary is to run `fault disk` followed by `run`. The first command causes a page fault in a Ring 3 device server. The second sends a new request through the surviving filesystem server and executes a WebAssembly module returned by the replacement driver.

```mermaid
flowchart TB
  Boot[UEFI or SeaBIOS] --> Limine --> Core
  subgraph Core[Ring 0]
    VMM[Frames, page tables and COW]
    CPU[Per-CPU ready queues and exceptions]
    Cap[Capability checks and IPC rendezvous]
  end
  subgraph Services[Ring 3]
    Disk[VirtIO block] <-->|sector buffer| VFS[RamFS and FAT32]
    VFS <-->|file buffer| Runtime[WASM runtime]
    Runtime -->|read-only pixel surface| HUD[Compositor]
    Input[PS/2 and COM1] --> HUD
    HUD <-->|command and line rings| Shell[AetherShell]
    Shell <-->|control and response rings| Runtime
    Shell <-->|framed plans| Serial[VirtIO serial]
  end
  Cap --> Services
  Serial <-->|Unix socket| Host[Python bridge]
  Host -. optional .-> Model[Local Ollama]
```

## A fault with two meanings

A page fault does not always mean that a task failed. When a process takes a checkpoint, the kernel builds a second page-table tree and removes write permission on both views of each private writable frame. The first subsequent write enters vector 14. A software bit distinguishes a shared COW page from ordinary read-only data. The kernel can resolve the former, invalidate one translation and retry the instruction. A write into executable code remains forbidden.

A fault that cannot be resolved returns to the scheduler. For a runtime with saved state, recovery replaces the live root, general registers and floating-point state with a checkpoint. A disk service instead starts with a fresh address space. The integration suite also launches three throwaway programs that access a null page, attempt to execute a stack page and write into code. The IPC benchmark continues after those faults.

## What belongs to a checkpoint

The application counter is stored in the WASM instance’s private linear memory. The console, session rings and application surface are shared. Rewinding restores the counter and repaints the surface from that value. The compositor remains live and its terminal records the intervening operations. The desktop test uses the emulated mouse to perform this sequence and compares a rectangular sample of the restored image byte for byte.

## Building blocks

- [Boot protocol and higher-half layout](decisions/001-boot.md)
- [Frame ownership and page-table cloning](decisions/002-memory.md)
- [Process-local authority](decisions/003-capabilities.md)
- [Userspace driver isolation and recovery](decisions/004-userspace.md)
- [System call ABI](syscalls.md)
- [Storage and WebAssembly profile](services.md)
- [Desktop controls and intent safety](desktop.md)

## Trust boundary

The supported demo machine is x86-64 QEMU q35. The kernel, bootloader and firmware are trusted. Kernel isolation is exercised by the integration tests. DMA-capable drivers are trusted to construct valid descriptors because this build has no IOMMU. Desktop services share a session region and trust one another to respect its ring ownership. The injected import available to interpreted code is narrower than the native runtime's authority.
