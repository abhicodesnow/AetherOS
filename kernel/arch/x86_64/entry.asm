bits 64
default rel
section .bss
align 16
global stack_base, stack_top
stack_base: resb 65536
stack_top:

section .text
global _start
extern kernel_main
_start:
    cli
    cld
    lea rsp, [stack_top]
    xor ebp, ebp
    call kernel_main
    ud2

global load_tables
load_tables:
    lgdt [rdi]
    push 0x08
    lea rax, [.reload]
    push rax
    retfq
.reload:
    mov ax, 0x10
    mov ss, ax
    mov ds, ax
    mov es, ax
    xor eax, eax
    mov fs, ax
    mov gs, ax
    mov ax, 0x28
    ltr ax
    lidt [rsi]
    ret

; Normalize the CPU error code before constructing the C++ InterruptFrame.
%assign vector 0
%rep 256
isr_%+vector:
%if vector != 8 && (vector < 10 || vector > 14) && vector != 17 && vector != 21 && vector != 29 && vector != 30
    push 0
%endif
    push vector
    jmp dispatch
%assign vector vector+1
%endrep

; Keep save and restore order coupled to the InterruptFrame layout.
%macro call_handler 15
%rep %0
    push %1
    %rotate 1
%endrep
    mov rdi, rsp
    mov rbx, rsp
    and rsp, -16
    call handle_interrupt
    mov rsp, rbx
%rep %0
    %rotate -1
    pop %1
%endrep
%endmacro

extern handle_interrupt
dispatch:
    cld
    call_handler rax,rbx,rcx,rdx,rsi,rdi,rbp,r8,r9,r10,r11,r12,r13,r14,r15
    cmp qword [rsp], 0x100
    jne .interrupt
    ; SYSRET faults in the kernel on a noncanonical RIP. Only use it for
    ; lower-half user addresses in frames synthesized by syscall_gate.
    mov rcx, [rsp+16]
    mov r11, rcx
    shr r11, 47
    jnz .invalid
    mov r11, [rsp+32]
    mov rsp, [rsp+40]
    o64 sysret
.invalid:
    ud2
.interrupt:
    add rsp, 16
    iretq

section .rodata
align 8
global isr_table
isr_table:
%assign vector 0
%rep 256
    dq isr_%+vector
%assign vector vector+1
%endrep

section .text
; SYSCALL leaves RSP untouched. Exchange GS only while retrieving the two
; stack pointers, then build the same frame as a user-originated interrupt.
global syscall_gate
syscall_gate:
    swapgs
    mov [gs:8], rsp
    mov rsp, [gs:0]
    push 0x1b
    push qword [gs:8]
    swapgs
    push r11
    push 0x23
    push rcx
    push 0
    push 0x100
    jmp dispatch

global enter_user
enter_user:
    mov rsp, rdi
    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rbp
    pop rdi
    pop rsi
    pop rdx
    pop rcx
    pop rbx
    pop rax
    add rsp, 16
    iretq
