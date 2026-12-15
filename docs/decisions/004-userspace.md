# 004 · Restart device protocols in userspace

## Failure to contain

A stale pointer in a storage driver should cost the system a driver instance. The compositor should keep presenting frames, the shell should keep its command history, and the VFS should be able to read the disk after the driver restarts.

## Boundary

A monolithic design would let a filesystem call the block driver directly, with no switch of page tables. That would also give the driver access to scheduler and memory allocator data structures. AetherOS pays for two synchronous rendezvous per sector to isolate the driver. The VFS gives the driver a sector number and an operation. A dedicated 512-byte window carries the data.

The kernel discovers the PCI function, limits access to its I/O BAR, and owns the DMA allocation. The Ring 3 process negotiates the device, initializes queues and interprets completions. Placing policy in the process lets it restart with a fresh copy of all private globals. The endpoint object outlives it, so the VFS can keep its existing handle.

## Recovery sequence

```mermaid
sequenceDiagram
  participant S as AetherShell
  participant K as Kernel
  participant D as Disk service
  participant F as VFS
  S->>K: Request a fault with the supervisor handle
  K->>D: Wake idle receiver with the test request
  D->>K: Page fault at address zero
  K->>K: Drop old root and rebuild user context
  K->>D: Dispatch replacement
  D->>D: Reset device and negotiate queue
  F->>D: Read a sector through the original endpoint
  D-->>F: Complete the read
```

A request accepted by the disk service can have side effects before a fault. The VFS receives an error for that case. Replaying a write requires stronger guarantees about device completion and filesystem transactions. The reproducible fault test uses an idle device and checks that the new service reads the application.

## Remaining trust

Page permissions protect CPU accesses. The device can perform DMA independently of the CPU page tables, so the block and console drivers remain trusted to program valid descriptors. An IOMMU would be needed to enforce a separate DMA address space. The shared session rings also assume that native desktop peers follow their producer and consumer roles.
