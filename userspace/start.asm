bits 64
section .text
global _start
extern user_main
_start:
    xor ebp, ebp
    call user_main
    ud2
