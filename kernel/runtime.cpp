#include <stddef.h>

// Freestanding compiler-generated calls for aggregate initialization and copies.
extern "C" void* memset(void* dest, int value, size_t count) {
    auto* bytes = static_cast<unsigned char*>(dest);
    for (size_t i = 0; i < count; ++i) bytes[i] = value;
    return dest;
}

extern "C" void* memcpy(void* dest, const void* src, size_t count) {
    auto* out = static_cast<unsigned char*>(dest);
    auto* in = static_cast<const unsigned char*>(src);
    for (size_t i = 0; i < count; ++i) out[i] = in[i];
    return dest;
}

extern "C" void* memmove(void* dest, const void* src, size_t count) {
    if (dest < src) return memcpy(dest, src, count);
    auto* out = static_cast<unsigned char*>(dest);
    auto* in = static_cast<const unsigned char*>(src);
    while (count) {
        --count;
        out[count] = in[count];
    }
    return dest;
}

extern "C" int memcmp(const void* a, const void* b, size_t count) {
    auto* x = static_cast<const unsigned char*>(a);
    auto* y = static_cast<const unsigned char*>(b);
    for (size_t i = 0; i < count; ++i)
        if (x[i] != y[i]) return x[i] - y[i];
    return 0;
}
