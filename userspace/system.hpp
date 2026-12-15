#pragma once
#include <aether/abi.hpp>
namespace sys {
using namespace abi;
inline int64_t call(Call number, Word handle = 0, Word a = 0, Word b = 0, Word c = 0, Word d = 0) {
    register Word arg5 asm("r8") = d;
    register Word arg4 asm("r10") = c;
    Word result;
    asm volatile("syscall" : "=a"(result) : "a"(number), "D"(handle), "S"(a), "d"(b),
                 "r"(arg4), "r"(arg5) : "rcx", "r11", "memory", "cc");
    return int64_t(result);
}

inline int64_t exchange(Call number, Handle handle, Message& m) {
    register Word w1 asm("r10") = m.data[1];
    register Word w2 asm("r8") = m.data[2];
    register Word w3 asm("r9") = m.data[3];
    register Word w4 asm("r12") = m.data[4];
    register Word w5 asm("r13") = m.data[5];
    register Word w6 asm("r14") = m.data[6];
    register Word w7 asm("r15") = m.data[7];
    Word result;
    asm volatile("syscall" : "=a"(result), "+S"(m.transfer), "+d"(m.data[0]),
                 "+r"(w1), "+r"(w2), "+r"(w3), "+r"(w4), "+r"(w5), "+r"(w6), "+r"(w7)
                 : "a"(number), "D"(handle) : "rcx", "r11", "memory", "cc");
    m.data[1] = w1;
    m.data[2] = w2;
    m.data[3] = w3;
    m.data[4] = w4;
    m.data[5] = w5;
    m.data[6] = w6;
    m.data[7] = w7;
    return int64_t(result);
}
inline void print(const char* text) {
    unsigned n = 0;
    while (text[n]) ++n;
    call(Call::print, console, Word(text), n);
}
[[noreturn]] inline void exit() {
    call(Call::exit);
    __builtin_trap();
}
}
