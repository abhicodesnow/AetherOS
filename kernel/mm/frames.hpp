#pragma once
#include <stdint.h>
struct limine_memmap_response;

namespace mm {
constexpr uint64_t page = 4096;
constexpr uint64_t page_mask = page - 1;
using Phys = uint64_t;
extern uint64_t direct_base;
template<typename T = void>
T* direct(Phys frame) {
    return reinterpret_cast<T*>(direct_base + frame);
}

struct FrameStats {
    uint64_t total, free, shared;
};
void init_frames(const limine_memmap_response& map, uint64_t offset);
FrameStats stats();
void occupancy(uint8_t* out, unsigned size);
Phys allocate(bool clear = true);
Phys dma_block(unsigned pages);
void retain(Phys frame);
void release(Phys frame);
uint32_t references(Phys frame);
}
