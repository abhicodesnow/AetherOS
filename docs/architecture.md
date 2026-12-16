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

## Desktop and application state

The [window manager](../servers/compositor/desktop.cpp) keeps a back-to-front list of visible windows and a saved frame for each maximized or snapped app. The top window owns keyboard focus. Pointer input walks the stack in reverse order. Serial console input always selects Terminal. The fourteen built-in app interfaces run inside the Ring 3 compositor. They share its address space and have one instance each. The kernel, service processes and WebAssembly runtime retain their existing isolation boundaries.

The [utility apps](../servers/compositor/apps.cpp) keep local session state. Notes transfers a bounded buffer through a mailbox to the runtime, which already owns the filesystem client endpoint. Notebook requests use the fixed path `/disk/NOTES.TXT`. A second mailbox transfers a versioned eight-byte record for `/disk/DESKTOP.CFG`. The runtime checks the signature and value ranges before loading a record and leaves unrecognized records alone. A release store publishes the pending operation and an acquire load transfers ownership to the reader. This leaves the compositor free to draw while the disk operation runs.

Each desk has an independent window stack. A window belongs to exactly one desk. Moving a window removes it from the source stack before focusing it on the destination. A separate list tracks open windows in order of recent use, even when minimized. The compositor samples the focused window before painting overlays, the dock or the pointer. Each preview has a fixed budget of 184 by 108 pixels. The dock and window overview reuse these pixels. A short blend between the previous and current buffers uses elapsed time, so input can continue during transitions. The compositor caches the scene under the dock and restores it when the hover changes. A title-bar drag freezes the lower windows, reuses the fade buffer for the moving window, and repaints the union of its old and new bounds plus the shadow. A change of snap target invalidates the cached scene. Release performs a full refresh. Sketch marks the area swept by the brush. Cursor damage covers the old and new positions even when many mouse packets arrive within a single display tick.

The [system windows](../servers/compositor/system_apps.cpp) read the metrics syscall, snapshot metadata and shared application surface. Actions use the shell command queue. The artwork segment is read-only and mapped only for the compositor. Its zero-filled pixel buffers use demand allocation.

## Trust boundary

The supported demo machine is x86-64 QEMU q35. The kernel, bootloader and firmware are trusted. Kernel isolation is exercised by the integration tests. DMA-capable drivers are trusted to construct valid descriptors because this build has no IOMMU. Desktop services share a session region and trust one another to respect its ring ownership. The injected import available to interpreted code is narrower than the native runtime's authority.

## Linux workspace

The [workspace guide](workspace.md) covers the separate Linux VM used by Bash, Files and Browser. The native ISO and offline tests remain independent of Linux. The optional [workspace test](../tests/workspace_session.py) installs packages, edits a file with Nano, exercises a Bash pipeline, checks stored data after shutdown and compares rendered pixels before and after a JavaScript click.
