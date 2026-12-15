section .rodata
align 16
global user_elf, user_elf_end
user_elf:
    incbin "user.elf"
user_elf_end:
