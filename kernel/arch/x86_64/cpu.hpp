#pragma once
#include <stdint.h>

namespace cpu {
inline void out8(uint16_t port, uint8_t data) {
    asm volatile("outb %0, %1" : : "a"(data), "Nd"(port));
}
inline uint8_t in8(uint16_t port) {
    uint8_t data;
    asm volatile("inb %1, %0" : "=a"(data) : "Nd"(port));
    return data;
}
[[noreturn]] inline void halt() {
    for (;;) asm volatile("cli; hlt");
}
[[noreturn]] inline void test_exit(uint8_t status) {
    out8(0xf4, status);
    halt();
}

void install_tables(unsigned id = 0);
void inject_double_fault();
constexpr uint8_t timer_vector = 0x40;
constexpr uint8_t spurious_vector = 0xff;
void start_timer(uint64_t rsdp, uint64_t hhdm);
void timer_interrupt();
uint64_t ticks();
}

namespace serial {
void init();
void write(const char* message);
void hex(uint64_t value);
void decimal(uint64_t value);
}

[[noreturn]] void panic(const char* reason);
