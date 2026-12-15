#pragma once
#include <stdint.h>

// Kept in sync with call_handler in entry.asm. Long mode always saves SS:RSP.
struct InterruptFrame {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rbp, rdi, rsi, rdx, rcx, rbx, rax;
    uint64_t vector, error, rip, cs, flags, rsp, ss;
};
static_assert(sizeof(InterruptFrame) == 22 * 8);
extern "C" [[noreturn]] void enter_user(const InterruptFrame* frame);
