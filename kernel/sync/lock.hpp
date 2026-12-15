#pragma once
#include <stdint.h>

namespace sync {
// Disable local interrupts before queuing so a timer cannot preempt the owner
// and spin on its own ticket. Nested guards restore IF in reverse order.
class TicketLock {
    uint32_t next = 0, serving = 0;
    friend class Guard;
};

class Guard {
    TicketLock& lock;
    uint64_t flags;
public:
    explicit Guard(TicketLock& l) : lock(l) {
        asm volatile("pushfq; pop %0; cli" : "=r"(flags) : : "memory");
        auto ticket = __atomic_fetch_add(&lock.next, 1, __ATOMIC_RELAXED);
        while (__atomic_load_n(&lock.serving, __ATOMIC_ACQUIRE) != ticket)
            asm volatile("pause");
    }
    Guard(const Guard&) = delete;
    Guard& operator=(const Guard&) = delete;
    ~Guard() {
        __atomic_fetch_add(&lock.serving, 1, __ATOMIC_RELEASE);
        if (flags & (1 << 9)) asm volatile("sti" : : : "memory");
    }
};
}
