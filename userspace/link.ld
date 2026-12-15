OUTPUT_FORMAT(elf64-x86-64)
ENTRY(_start)
PHDRS {
    text PT_LOAD FLAGS(5);
    rodata PT_LOAD FLAGS(4);
    data PT_LOAD FLAGS(6);
    /* OS-specific flag selects compositor-only zero-filled pages. */
    pixels PT_LOAD FLAGS(0x00100006);
}
SECTIONS {
    . = 0x400000;
    .text : { *(.text .text.*) } :text
    .rodata ALIGN(4096) : { *(.rodata .rodata.*) } :rodata
    .data ALIGN(4096) : { *(.data .data.*) } :data
    .bss ALIGN(4096) : { *(.bss .bss.*) *(COMMON) } :data
    .pixels ALIGN(4096) (NOLOAD) : { *(.pixels) } :pixels
    /DISCARD/ : { *(.eh_frame*) *(.note*) *(.comment*) }
}
