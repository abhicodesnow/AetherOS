# AetherOS x86-64 syscall ABI

The shared [ABI header](../include/aether/abi.hpp) defines numbers, handles and errors. User code uses [system.hpp](../userspace/system.hpp). Each task has an independent lower-half address space, register frame and capability table. A task is pinned to one processor. Synchronous endpoints pair tasks on the same CPU. Shared rings support bulk exchange.

## Calling convention

Use SYSCALL with the operation in RAX, handle in RDI, then RSI, RDX, R10 and R8. RCX and R11 are clobbered. A signed RAX result below zero is an error. The gate exchanges GS while switching stacks and masks interrupts before touching the kernel stack. Return from a syscall uses SYSRET after checking the saved instruction pointer. Initial entry and interrupted contexts use IRETQ.

| Operation | Required authority | Arguments and result |
| --- | --- | --- |
| yield | own thread | Requeue at the tail of the priority FIFO |
| ticks | own thread | BSP time in 10 ms units |
| print | console WRITE | RSI points to at most 256 bytes, RDX gives the length |
| map | frame READ and requested rights | RSI page address, RDX READ or WRITE, R10 frame index |
| send | endpoint WRITE | Block until a receiver takes the message |
| receive | endpoint READ | Block until a sender supplies a message |
| drop | live handle | Invalidate the local slot |
| revoke | REVOKE | Advance object epoch and retain the revoking slot |
| checkpoint | own process WRITE | Save registers and private memory, return 0 |
| rewind | own process WRITE | RSI selects a checkpoint from 1 through 4, or 0 for newest. Consume that state and return 1 at its checkpoint |
| history | own process WRITE | Number of retained checkpoints |
| sleep | own thread | RSI gives the sleep interval in 10 ms units |
| wait_frame | display WRITE | Park until the next 60 Hz frame boundary |
| screen | display WRITE | Return display geometry through RSI and map the linear framebuffer |
| metrics | telemetry READ | Copy a bounded snapshot of kernel counters to RSI |
| input, ps2 | input READ or READ and WRITE | Receive serial input or access controller ports |
| irq_ack | input WRITE | Reenable pending PS/2 lines after draining the controller |
| port_in, port_out | device READ or WRITE | Access a bounded offset and width inside the assigned I/O BAR |
| dma | device WRITE | Map a 64 KiB shared DMA region and return its physical address |
| driver_fault | supervisor WRITE | RSI selects an idle disk (0) or a sleeping input, serial or WASM task by role |
| exit | own thread | Release address space and stop |
| finish | test harness WRITE | Only issued to the integration test processes |

## Messages and capabilities

Eight payload words travel in RDX, R10, R8, R9, R12, R13, R14 and R15. RSI may designate a capability to grant, with the handle in its low 32 bits and a subset of its rights in its high 32 bits. On receive RSI holds a fresh local handle or zero. The receiver cannot select the destination slot. An attenuated grant requires GRANT in addition to all requested permissions. Revocation invalidates outstanding tokens including queued grants. Already established shared mappings remain shared until unmapped or process exit.

The initial low slots are reserved for bootstrapped capabilities. Dynamic handles encode an 8-bit slot and a 24-bit generation. At generation exhaustion the slot retires. A caller cannot reference another process's table. The kernel bounds-checks the slot and compares the generation, object epoch, type and rights before use. Shared memory is NX and grants cannot introduce execute rights.

## Testing

The IPC guest exercises a forbidden handle, a forbidden grant, a valid grant with attenuated rights, revocation, stack rewind, timer preemption, remote CPU entry, and user faults on null access, stack execution and code writes. The benchmark guest verifies each word of one million register round trips. A second measurement moves 4 KiB blocks through a two-slot shared ring with synchronous notifications. The measurements include validation, scheduling and user code.
