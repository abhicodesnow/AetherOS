# 001 · Boot through Limine on x86-64

**Status** Accepted for the bootstrap kernel

## Context

Before it can allocate a page, AetherOS needs a physical memory map, a virtual address for accessing physical RAM and a reliable way to find the ACPI tables. The kernel should use the same entry point under OVMF and SeaBIOS so both firmware paths can run the same interrupt tests.

## Decision

Use the Limine protocol and link the kernel at `0xffffffff80000000`. Limine enters long mode, loads the ELF segments and provides a higher-half direct map (HHDM). The kernel requests the memory map, HHDM offset, RSDP, firmware type and executable command line. It installs a private stack before entering C++.

This keeps early mode switching and temporary page-table construction out of the kernel. A Multiboot2 path would require extra startup code and a separate handoff for these mappings. The tradeoff is a dependency on the Limine boot contract and its versioned address conventions.

## Constraints

The pinned Limine v8 build uses protocol base revision 2. In that revision the RSDP response is already a virtual address, while pointers inside ACPI tables are physical. Only the latter need the HHDM offset. The bootstrap parser uses the guaranteed low 4 GiB mapping and rejects tables outside it.

When the kernel takes over paging, it must preserve the live kernel stack, descriptor tables, code, data and boot information. The local and I/O APIC pages need explicit device mappings. Revisit the base revision once the kernel can map firmware tables and device memory independently.

The [boot tests](../../tests/boot.py) check the ELF segment permissions, both firmware paths, timer delivery and exception dispatch. ELF permissions alone do not establish a runtime W^X policy for future address spaces.
