#include <limine.h>
#include "space.hpp"
#include "arch/x86_64/cpu.hpp"
#include "sync/lock.hpp"

namespace mm {
uint64_t direct_base;
namespace {
// One bit per free frame. A stack of nonempty words bounds the search for
// space even when the physical address space is heavily fragmented.
struct Group {
    uint64_t available;
    uint32_t next;
    uint32_t refs[64];
};
Group* groups;
constexpr uint32_t end = UINT32_MAX;
constexpr uint32_t reserved = UINT32_MAX;
uint32_t head = end;
uint64_t limit;
FrameStats counts;
sync::TicketLock lock;

uint32_t& checked(Phys address) {
    const auto index = address / page;
    if (!address || (address & page_mask) || index >= limit) panic("invalid frame address");
    auto& refs = groups[index / 64].refs[index % 64];
    if (!refs || refs == reserved) panic("unowned frame");
    return refs;
}

void make_free(uint64_t index) {
    auto& group = groups[index / 64];
    if (!group.available) {
        group.next = head;
        head = index / 64;
    }
    group.available |= 1ull << (index % 64);
    group.refs[index % 64] = 0;
    ++counts.free;
}
}

void init_frames(const limine_memmap_response& map, uint64_t offset) {
    direct_base = offset;
    Phys storage = 0;
    uint64_t largest = 0;
    for (uint64_t i = 0; i < map.entry_count; ++i) {
        const auto& r = *map.entries[i];
        if (r.type != LIMINE_MEMMAP_USABLE) continue;
        if ((r.base | r.length) & page_mask || r.base + r.length < r.base)
            panic("invalid usable memory range");
        auto top = (r.base + r.length) / page;
        if (top > limit) limit = top;
        if (r.length > largest) {
            largest = r.length;
            storage = r.base;
        }
    }
    if (!limit || limit > (heap_base - offset) / page) panic("unsupported physical address space");
    const auto words = (limit + 63) / 64;
    const auto bytes = (words * sizeof(Group) + page_mask) & ~page_mask;
    if (bytes > largest) panic("insufficient contiguous memory for frame metadata");
    groups = direct<Group>(storage);
    for (uint64_t i = 0; i < words; ++i) {
        groups[i].available = 0;
        for (auto& count : groups[i].refs) count = reserved;
    }
    for (uint64_t i = 0; i < map.entry_count; ++i) {
        const auto& r = *map.entries[i];
        if (r.type != LIMINE_MEMMAP_USABLE) continue;
        for (Phys addr = r.base; addr < r.base + r.length; addr += page) {
            if (!addr || (addr >= storage && addr < storage + bytes)) continue;
            auto index = addr / page;
            if (groups[index / 64].refs[index % 64] != reserved) panic("overlapping memory map");
            make_free(index);
        }
    }
    counts.total = counts.free;
}

void occupancy(uint8_t* out, unsigned size) {
    sync::Guard guard(lock);
    for (unsigned i = 0; i < size; ++i) {
        auto& g = groups[(limit * i / size) / 64];
        unsigned free = __builtin_popcountll(g.available);
        out[i] = 64 - free;
        for (auto refs : g.refs) {
            if (refs != reserved && refs > 1) out[i] |= 0x80;
        }
    }
}

FrameStats stats() {
    sync::Guard guard(lock);
    return counts;
}

Phys allocate(bool clear) {
    Phys address;
    {
        sync::Guard guard(lock);
        if (head == end) return 0;
        auto& group = groups[head];
        const unsigned bit = __builtin_ctzll(group.available);
        address = (uint64_t(head) * 64 + bit) * page;
        group.available &= group.available - 1;
        if (!group.available) head = group.next;
        group.refs[bit] = 1;
        --counts.free;
    }
    if (clear) __builtin_memset(direct(address), 0, page);
    return address;
}

void retain(Phys frame) {
    sync::Guard guard(lock);
    auto& refs = checked(frame);
    if (refs == reserved - 1) panic("frame reference overflow");
    if (++refs == 2) ++counts.shared;
}

void release(Phys frame) {
    sync::Guard guard(lock);
    auto& refs = checked(frame);
    if (--refs == 1) --counts.shared;
    if (!refs) make_free(frame / page);
}

uint32_t references(Phys frame) {
    sync::Guard guard(lock);
    return checked(frame);
}
}

namespace mm {
// Legacy VirtIO split queues require a physically contiguous DMA range.
// Scan free words only at device discovery, outside the single-page fast path.
Phys dma_block(unsigned pages) {
    if (!pages || pages > 32) return 0;
    const uint64_t mask = (1ull << pages) - 1;
    sync::Guard guard(lock);
    auto* link = &head;
    while (*link != end) {
        const auto word = *link;
        auto& group = groups[word];
        if (word < (1ull << 32) / (64 * page)) {
            for (unsigned offset = 0; offset + pages <= 64; ++offset) {
                const auto bits = mask << offset;
                if ((group.available & bits) != bits) continue;
                group.available &= ~bits;
                if (!group.available) *link = group.next;
                for (unsigned i = 0; i < pages; ++i) group.refs[offset + i] = 1;
                counts.free -= pages;
                auto start = (uint64_t(word) * 64 + offset) * page;
                __builtin_memset(direct(start), 0, pages * page);
                return start;
            }
        }
        link = &group.next;
    }
    return 0;
}
}
