#pragma once
#include "arch/x86_64/frame.hpp"
#include "cap/space.hpp"
#include "mm/space.hpp"

namespace sched {
enum class State { empty, ready, running, send, receive, dead, sleeping };
struct alignas(16) Fpu {
    uint16_t control = 0x37f;
    uint8_t reserved[22]{};
    uint32_t mxcsr = 0x1f80;
    uint8_t registers[484]{};
    void save() { asm volatile("fxsave64 %0" : "=m"(*this)); }
    void restore() const { asm volatile("fxrstor64 %0" : : "m"(*this)); }
};
static_assert(sizeof(Fpu) == 512);
struct Snapshot {
    mm::Space memory;
    Fpu fpu;
    InterruptFrame registers;
};
struct Task {
    Fpu fpu{};
    InterruptFrame registers{};
    mm::Space memory{};
    cap::Space caps{};
    Snapshot history[4]{};
    unsigned depth = 0;
    cap::Token attached{};
    struct Status {
        uint32_t value = 0;
        void operator=(State s) { __atomic_store_n(&value, uint32_t(s), __ATOMIC_RELAXED); }
        State load() const { return State(__atomic_load_n(&value, __ATOMIC_RELAXED)); }
    } state;
    Task* next = nullptr;
    unsigned priority = 0, core = 0;
    uint64_t deadline = 0, last_attempt = 0;
    unsigned consecutive = 0;
    bool fault_at_sleep = false;
    abi::Role role{};
};

// Intrusive FIFO. A task is on exactly one ready or endpoint queue, or running.
struct Queue {
    Task* head = nullptr;
    Task* tail = nullptr;
    void push(Task& task) {
        task.next = nullptr;
        if (tail) tail->next = &task;
        else head = &task;
        tail = &task;
    }
    Task* pop() {
        Task* item = head;
        if (item) {
            head = item->next;
            if (!head) tail = nullptr;
            item->next = nullptr;
        }
        return item;
    }
};
}
