# 002 · Frame ownership and copy-on-write

A frame is 4 KiB. The allocator reserves its metadata in the largest usable Limine range and leaves firmware, bootloader and kernel ranges untouched. A stack of nonempty 64-bit bitmap words gives constant-time frame selection. A reference count distinguishes ownership from sharing. Physical address zero is the allocation-failure sentinel.

## Ownership

Each successful allocation produces one reference. Mapping a managed page transfers that reference to the address space. Sharing a frame requires another reference. Unmapping a leaf or destroying an inactive root releases its references. Empty intermediate page tables are reclaimed at root destruction. The slab allocator uses a permanent, supervisor-only NX heap alias and returns empty slabs to the frame allocator immediately.

The kernel owns the upper half. A private four-level root holds user mappings in the lower half. Permissions are read-only, read/write with NX, or read/execute. The direct map and the heap alias are NX. Boot splits huge direct mappings covering kernel code or constants to prevent writable aliases. CR0.WP makes the kernel respect read-only page permissions. SMAP and SMEP are enabled when present. Kernel copies translate individual user pages and check permissions, including at page boundaries.

## Checkpoints

A snapshot duplicates private page tables and shares their leaf frames. Writable private mappings become read-only with a software COW bit in both roots. A CR3 reload invalidates stale writable translations in the active address space. The first write either allocates a copy or restores write access to the final owner. Explicit shared IPC pages remain live across checkpoints. Rewinding memory does not undo external device actions.

Only one processor may execute or mutate a particular address space at a time. This permits local invalidation without interprocessor TLB shootdowns. The frame allocator is protected by an interrupt-safe ticket lock.

## Verification

The memory guest allocates 100,000 slab objects, frees interleaved lists, takes a 4 MiB snapshot, forces a write fault, verifies isolation and releases both spaces. It compares frame counts at each boundary. Run `make bench` for five independent samples per size in `build/memory.csv`. Elapsed guest TSC ticks include interrupt and emulator scheduling noise. Measurements under software emulation do not establish KVM latency.
