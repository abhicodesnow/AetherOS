#pragma once
#include "frames.hpp"

namespace mm {
constexpr uint64_t user_end = 1ull << 47;
constexpr uint64_t heap_base = 0xffff900000000000;
enum class Access { read, write, execute, zero };

// The caller serializes modifications. An address space runs on at most one
// processor at a time. Kernel mappings are common to every root.
struct Space {
    Phys root = 0;
    bool create();
    void activate() const;
    void destroy();

    // A successful mapping consumes one frame reference. A failed one consumes none.
    bool map(uint64_t address, Phys frame, Access access, bool shared = false);
    bool map_device(uint64_t address, Phys frame);
    bool unmap(uint64_t address);
    Phys resolve(uint64_t address, Access required = Access::read) const;
    bool clone(Space& target, bool eager = false);
    bool cow(uint64_t address);
    bool copy_in(void* dst, uint64_t src, uint64_t size) const;
    bool copy_out(uint64_t dst, const void* src, uint64_t size);
};
extern Space kernel_space;
void init_paging(Phys kernel_base, uint64_t virtual_base);
void protect_cpu();
void selftest(bool measure);
bool handle_write_fault(uint64_t address, uint64_t error);
uint64_t cow_faults();
bool smap_enabled();
}
