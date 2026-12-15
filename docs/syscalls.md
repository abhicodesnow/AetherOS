# AetherOS x86-64 syscall ABI

The shared [ABI header](../include/aether/abi.hpp) defines numbers, handles and errors. User code uses [system.hpp](../userspace/system.hpp). Each task has an independent lower-half address space, register frame and capability table. A task is pinned to one processor. Synchronous endpoints pair tasks on the same CPU. Shared rings support bulk exchange.

## Calling convention

Use SYSCALL with the operation in RAX, handle in RDI, then RSI, RDX, R10 and R8. RCX and R11 are clobbered. A signed RAX result below zero is an error. The gate exchanges GS while switching stacks and masks interrupts before touching the kernel stack. Return from a syscall uses SYSRET after checking the saved instruction pointer. Initial entry and interrupted contexts use IRETQ.

| Operation | Required authority | Arguments and result |
| --- | --- | --- |
| yield | own thread | Requeue at the tail of the priority FIFO |
| ticks | own thread | BSP timer ticks |
| print | console WRITE | RSI points to at most 256 bytes, RDX gives the length |
| map | frame READ and requested rights | RSI page address, RDX READ or WRITE, R10 frame index |
| send | endpoint WRITE | Block until a receiver takes the message |
| receive | endpoint READ | Block until a sender supplies a message |
| drop | live handle | Invalidate the local slot |
| revoke | REVOKE | Advance object epoch and retain the revoking slot |
| checkpoint | own process WRITE | Save registers and private memory, return 0 |
| rewind | own process WRITE | Consume saved state, returning 1 at the original checkpoint |
| exit | own thread | Release address space and stop |
| finish | test harness WRITE | Only issued to the integration test processes |

## Messages and capabilities

Eight payload words travel in RDX, R10, R8, R9, R12, R13, R14 and R15. RSI may designate a capability to grant, with the handle in its low 32 bits and a subset of its rights in its high 32 bits. On receive RSI holds a fresh local handle or zero. The receiver cannot select the destination slot. An attenuated grant requires GRANT in addition to all requested permissions. Revocation invalidates outstanding tokens including queued grants. Already established shared mappings remain shared until unmapped or process exit.

The initial low slots are reserved for bootstrapped capabilities. Dynamic handles encode an 8-bit slot and a 24-bit generation. At generation exhaustion the slot retires. A caller cannot reference another process's table. The kernel bounds-checks the slot and compares the generation, object epoch, type and rights before use. Shared memory is NX and grants cannot introduce execute rights.

## Testing

The IPC guest exercises a forbidden handle, a forbidden grant, a valid grant with attenuated rights, revocation, stack rewind, timer preemption, remote CPU entry, and user faults on null access, stack execution and code writes. The benchmark guest verifies each word of one million register round trips. A second measurement moves 4 KiB blocks through a two-slot shared ring with synchronous notifications. The measurements include validation, scheduling and user code.
