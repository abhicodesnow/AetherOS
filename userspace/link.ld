OUTPUT_FORMAT(elf64-x86-64)
ENTRY(_start)
PHDRS {
    text PT_LOAD FLAGS(5);
    rodata PT_LOAD FLAGS(4);
    artwork PT_LOAD FLAGS(0x00100004);
    data PT_LOAD FLAGS(6);
    /* OS-specific flag selects compositor-only pixel and artwork pages. */
    pixels PT_LOAD FLAGS(0x00100006);
}
SECTIONS {
    . = 0x400000;
    .text : { *(.text .text.*) } :text
    .rodata ALIGN(4096) : { *(.rodata .rodata.*) } :rodata
    .art ALIGN(4096) : { *(.art) } :artwork
    .data ALIGN(4096) : { *(.data .data.*) } :data
    .bss ALIGN(4096) : { *(.bss .bss.*) *(COMMON) } :data
    /* _start has no constructor runner. Reject dynamic globals instead of
       appending an orphan .init_array after the zero-filled pixel segment. */
    .init_array : { *(.init_array*) } :data
    ASSERT(SIZEOF(.init_array) == 0, "Use constant initialization in userspace")
    .pixels ALIGN(4096) (NOLOAD) : { *(.pixels) } :pixels
    /DISCARD/ : { *(.eh_frame*) *(.note*) *(.comment*) }
}
