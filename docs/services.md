# Storage and runtime services

QEMU presents a legacy VirtIO PCI block device to the guest. The kernel identifies BAR0 on bus zero, allocates a contiguous DMA window below 4 GiB, and grants the disk process a device capability. The Ring 3 driver negotiates the queue, publishes descriptors and polls completions. It transfers one 512-byte sector per VFS request. PCI configuration space remains kernel-only. Device access uses bounded port offsets. There is no IOMMU, so a DMA-capable service is trusted to construct descriptors correctly.

The VFS process has a private address space and two synchronous endpoints. It copies between its disk sector window and a separate application buffer. The current file protocol uses one caller at a time and a 12 KiB per-file limit. The path occupies bytes 16 through 63 of a register message. The first word selects read or replacement, the second carries the length, and the first response word returns a byte count or error.

- `/ram` has eight in-memory files.
- `/disk` uses the FAT32 layout produced by [disk.py](../tools/disk.py). It supports short names, 512-byte clusters, mirrored allocation tables and a single root cluster. The VFS stages a replacement in fresh clusters before changing the directory entry. Power loss can still leak clusters. Keep this development volume separate from valuable files.
- The application `/disk/DEMO.WAS` is compiled from [hello.cpp](../userspace/apps/hello.cpp) and protected from replacement through this VFS.

The WASM process copies module bytes out of shared memory, validates all supported sections and instructions, and then executes the entry point with one local handle. This profile allows bounded i32 arithmetic, checked 32-bit loads and stores, parameters, constants, data segments and an explicit `aether.write` import. The C++ demo exports `run`, `value` and `increment`. The last two access a counter in WASM linear memory. The interpreter rejects unsupported control flow, additional functions and imports. The module cannot name arbitrary kernel handles. Linear memory is capped at 128 KiB and writes are limited to 256 bytes at a time.

## Persistence and recovery

A normal QEMU run copies the seed image to `state/aether.img` only on first use. `make clean` leaves the disk intact. Test boots always use a disposable copy. Rebuilding a WASM app updates the seed image. To try a new seed without losing data, move the existing image aside while QEMU is stopped.

The storage test injects a null access during disk service startup, before accepting requests. The supervisor destroys the failed address space, creates a new one, and resumes the task. A PIT-calibrated TSC measures address-space teardown, ELF reload and preparation of the replacement register frame. Device negotiation happens after dispatch. The guest then initializes VirtIO, exercises multi-cluster writes, checks path restrictions and executes the disk-backed module. The interactive `fault disk` command exercises the same supervisor after the driver has started. It can inject a fault only while the driver is waiting for work. Recovery of an in-flight disk write is outside this test.

## Standalone boot and fault handling

Use `python3 tools/qemu.py --iso-only` to boot without the block device or host intent bridge. If no volume mounts, the VFS seeds `/ram/DEMO.WAS` from the same compiled module embedded in the ISO. The desktop and checkpoints still work. Storage is temporary, and plans requiring the host bridge will time out.

The supervisor monitors the disk, input, VirtIO console and WASM tasks. A fault restores a retained runtime checkpoint when possible. Otherwise the supervisor reloads a fresh ELF, subject to a per-task limit of three restarts in a burst. The limit resets after a second without faults. The disk path reports a failed outstanding request to the VFS, since retrying a write after a driver failure could repeat a partially completed operation. The integration suite injects faults while the services are idle. A restart time is the interval to a new register frame, and the subsequent functional check covers device setup.
