#pragma once
#include <stdint.h>

namespace abi {
// Single-producer, single-consumer ring. Counters are monotonic modulo 2^32.
// One peer owns each counter. Untrusted peers cannot index outside the ring.
template<class T, uint32_t N>
struct Ring {
    static_assert(N && !(N & (N - 1)));
    alignas(64) uint32_t head;
    alignas(64) uint32_t tail;
    alignas(64) T values[N];
    bool push(const T& input) {
        auto pos = __atomic_load_n(&head, __ATOMIC_RELAXED);
        if (pos - __atomic_load_n(&tail, __ATOMIC_ACQUIRE) >= N) return false;
        values[pos & (N - 1)] = input;
        __atomic_store_n(&head, pos + 1, __ATOMIC_RELEASE);
        return true;
    }
    bool pop(T& out) {
        auto pos = __atomic_load_n(&tail, __ATOMIC_RELAXED);
        auto pending = __atomic_load_n(&head, __ATOMIC_ACQUIRE) - pos;
        if (!pending || pending > N) return false;
        out = values[pos & (N - 1)];
        __atomic_store_n(&tail, pos + 1, __ATOMIC_RELEASE);
        return true;
    }
};
}
