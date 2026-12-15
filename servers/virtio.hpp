#pragma once
#include "system.hpp"
namespace virtio {
using namespace abi;
inline int64_t in(unsigned offset, unsigned width) {
    return sys::call(Call::port_in, device, offset, width);
}
inline bool out(unsigned offset, unsigned width, unsigned value) {
    return sys::call(Call::port_out, device, offset, width, value) == 0;
}
inline Word begin() {
    auto address = sys::call(Call::dma, device);
    if (address <= 0 || !out(18, 1, 0) || in(18, 1) || !out(18, 1, 1) ||
        !out(18, 1, 3) || !out(4, 4, 0)) return 0;
    return address;
}
struct Descriptor {
    uint64_t address;
    uint32_t length;
    uint16_t flags;
    uint16_t next;
};
struct Completion {
    uint32_t id, bytes;
};
struct Queue {
    Descriptor* descriptors;
    volatile uint16_t* available;
    volatile uint16_t* used;
    uint16_t size, number, consumed;

    bool init(Word dma, unsigned index, unsigned offset) {
        if (offset > 0xc000 || (offset & 4095) || !out(14, 2, index)) return false;
        size = in(12, 2);
        if (size < 3 || size > 512 || (size & (size - 1))) return false;
        number = index;
        consumed = 0;
        auto base = dma_va + offset;
        descriptors = reinterpret_cast<Descriptor*>(base);
        __builtin_memset(descriptors, 0, 16384);
        available = reinterpret_cast<volatile uint16_t*>(descriptors + size);
        available[0] = 1; // suppress interrupts while polling
        used = reinterpret_cast<volatile uint16_t*>((Word(available + 3 + size) + 4095) & ~4095ull);
        if (Word(used) + 6 + size * sizeof(Completion) > base + 16384) return false;
        return out(8, 4, (dma + offset) >> 12);
    }
    bool submit(uint16_t head) {
        auto index = available[1];
        available[2 + index % size] = head;
        __atomic_thread_fence(__ATOMIC_RELEASE);
        available[1] = index + 1;
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        return out(16, 2, number);
    }
    bool poll(Completion& result) {
        if (consumed == used[1]) return false;
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        auto& record = reinterpret_cast<volatile Completion*>(used + 2)[consumed++ % size];
        result = {record.id, record.bytes};
        return true;
    }
};
}
