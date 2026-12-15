#pragma once
#include <stdint.h>

namespace text {
inline bool equal(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}
inline bool prefix(const char* a, const char* b) {
    while (*b) if (*b++ != *a++) return false;
    return true;
}
inline unsigned length(const char* s) {
    unsigned n = 0;
    while (s[n]) ++n;
    return n;
}
template<unsigned N>
struct Buffer {
    char data[N]{};
    unsigned used = 0;
    Buffer& add(char c) {
        if (used + 1 < N) {
            data[used++] = c;
            data[used] = 0;
        }
        return *this;
    }
    Buffer& add(const char* s) {
        while (*s) add(*s++);
        return *this;
    }
    Buffer& num(uint64_t value, unsigned digits = 1) {
        if (value >= 10 || digits > 1) num(value / 10, digits > 1 ? digits - 1 : 1);
        return add(char('0' + value % 10));
    }
    Buffer& hex(uint64_t value) {
        if (value >= 16) hex(value / 16);
        return add("0123456789abcdef"[value % 16]);
    }
    Buffer& pad(unsigned pos) {
        while (used < pos && used + 1 < N) add(' ');
        return *this;
    }
};
using String = Buffer<88>;
}
