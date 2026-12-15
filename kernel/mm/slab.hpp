#pragma once
#include "space.hpp"
#include "arch/x86_64/cpu.hpp"
#include "sync/lock.hpp"

namespace mm {
// One 4 KiB page per slab. The kernel heap is a permanent NX alias of the
// direct map, so returning the backing frame requires no TLB shootdown.
template<typename T>
class Slab {
    static_assert(__is_trivial(T) && sizeof(T) >= 8 && sizeof(T) <= 2048);
    static constexpr unsigned header_bytes = alignof(T) > 128 ? alignof(T) : 128;
    static constexpr unsigned capacity = (page - header_bytes) / sizeof(T);
    static constexpr unsigned words = (capacity + 63) / 64;
    struct Header {
        Slab* owner;
        Header* prev;
        Header* next;
        unsigned used;
        uint64_t taken[words];
    };
    static_assert(sizeof(Header) <= header_bytes);
    Header* partial = nullptr;
    sync::TicketLock lock;

    void insert(Header* h) {
        h->next = partial;
        h->prev = nullptr;
        if (partial) partial->prev = h;
        partial = h;
    }
    void remove(Header* h) {
        if (h->prev) h->prev->next = h->next;
        else partial = h->next;
        if (h->next) h->next->prev = h->prev;
    }
public:
    T* get() {
        sync::Guard guard(lock);
        if (!partial) {
            auto frame = allocate();
            if (!frame) return nullptr;
            auto* h = reinterpret_cast<Header*>(heap_base + frame);
            h->owner = this;
            insert(h);
        }
        auto* h = partial;
        unsigned word = 0;
        while (h->taken[word] == UINT64_MAX) ++word;
        unsigned bit = __builtin_ctzll(~h->taken[word]);
        h->taken[word] |= 1ull << bit;
        if (++h->used == capacity) remove(h);
        auto* slot = reinterpret_cast<T*>(uint64_t(h) + header_bytes) + 64 * word + bit;
        __builtin_memset(slot, 0, sizeof(T));
        return slot;
    }

    void put(T* item) {
        sync::Guard guard(lock);
        auto* h = reinterpret_cast<Header*>(uint64_t(item) & ~page_mask);
        auto offset = (uint64_t(item) & page_mask) - header_bytes;
        auto i = offset / sizeof(T);
        if (h->owner != this || offset % sizeof(T) || i >= capacity ||
            !(h->taken[i / 64] & (1ull << (i % 64)))) panic("invalid slab free");
        h->taken[i / 64] &= ~(1ull << (i % 64));
        if (h->used-- == capacity) insert(h);
        if (!h->used) {
            remove(h);
            h->owner = nullptr;
            release(uint64_t(h) - heap_base);
        }
    }
};
}
