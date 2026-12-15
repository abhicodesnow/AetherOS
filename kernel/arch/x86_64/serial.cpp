#include "cpu.hpp"

namespace serial {
constexpr uint16_t com1 = 0x3f8;

void init() {
    cpu::out8(com1 + 1, 0);
    cpu::out8(com1 + 3, 0x80);
    cpu::out8(com1, 1); // Divisor 1, 115200 baud
    cpu::out8(com1 + 1, 0);
    cpu::out8(com1 + 3, 3); // 8N1
    cpu::out8(com1 + 2, 0xc7);
    cpu::out8(com1 + 4, 0x0b);
}

static void put(char c) {
    for (unsigned tries = 0; tries < 100000; ++tries) {
        if (cpu::in8(com1 + 5) & 0x20) {
            cpu::out8(com1, c);
            return;
        }
    }
}

void write(const char* message) {
    while (*message) {
        if (*message == '\n') put('\r');
        put(*message++);
    }
}

void hex(uint64_t value) {
    write("0x");
    for (int shift = 60; shift >= 0; shift -= 4)
        put("0123456789abcdef"[(value >> shift) & 15]);
}

void decimal(uint64_t value) {
    char digits[20];
    unsigned count = 0;
    do {
        digits[count++] = '0' + value % 10;
        value /= 10;
    } while (value);
    while (count) put(digits[--count]);
}
}
