#include "slab.hpp"

namespace mm {
namespace {
void check(bool ok) {
    if (!ok) panic("memory self-test failed");
}

struct Node {
    Node* next;
    uint64_t value;
    uint64_t payload[6];
};

void stress() {
    Slab<Node> pool;
    Node* list = nullptr;
    // Interleave two lists to exercise the transition from full to partial.
    Node* other = nullptr;
    for (unsigned i = 0; i < 100000; ++i) {
        Node* node = pool.get();
        check(node && !node->value);
        node->value = i;
        auto& head = (i & 1) ? list : other;
        node->next = head;
        head = node;
    }
    for (unsigned parity = 0; parity < 2; ++parity) {
        auto* item = parity ? list : other;
        for (int i = 99998 + parity; i >= 0; i -= 2) {
            check(item && item->value == unsigned(i));
            auto* next = item->next;
            pool.put(item);
            item = next;
        }
        check(!item);
    }
}

constexpr uint64_t base = 0x400000;
void populate(Space& space, unsigned mib) {
    check(space.create());
    for (unsigned i = 0; i < mib * 256; ++i) {
        auto frame = allocate();
        check(frame && space.map(base + i * page, frame, Access::write));
        *direct<unsigned>(frame) = i + 1;
    }
}

void exercise_cow() {
    Space process, saved;
    populate(process, 4);
    const auto original = process.resolve(base);
    check(!process.map(base, original, Access::read));
    check(!process.resolve(base, Access::execute));
    check(!process.map(0, original, Access::write));
    check(!process.map(user_end, original, Access::write));
    process.activate();
    check(process.clone(saved));
    check(references(original) == 2 && !process.resolve(base, Access::write));
    const auto before = cow_faults();
    // Perform an actual supervisor write to a COW user page with CR0.WP set.
    // STAC authorizes this single test instruction when SMAP is active.
    if (smap_enabled()) asm volatile("stac" : : : "memory");
    *reinterpret_cast<volatile unsigned*>(base) = 9001;
    if (smap_enabled()) asm volatile("clac" : : : "memory");
    check(cow_faults() == before + 1);
    check(references(original) == 1 && process.resolve(base) != original);
    check(*direct<unsigned>(process.resolve(base)) == 9001);
    uint64_t marker = 0x123456789abcll, observed = 0;
    check(process.copy_out(base + page - 4, &marker, sizeof(marker)));
    check(process.copy_in(&observed, base + page - 4, sizeof(observed)) && observed == marker);
    check(!process.copy_out(user_end - 2, &marker, 8));
    check(!process.copy_in(&observed, UINT64_MAX, 1));
    saved.activate();
    process.destroy();
    check(*direct<unsigned>(saved.resolve(base)) == 1);
    check(saved.cow(base) && saved.resolve(base, Access::write) == original);
    check(saved.unmap(base) && !saved.unmap(base));
    kernel_space.activate();
    saved.destroy();
}

uint64_t timestamp() {
    uint32_t lo, hi;
    asm volatile("lfence; rdtsc; lfence" : "=a"(lo), "=d"(hi) : : "memory");
    return (uint64_t(hi) << 32) | lo;
}

void benchmark(unsigned mib) {
    for (unsigned i = 0; i < 5; ++i) {
        Space original;
        populate(original, mib);
        Space cow, full;
        auto start = timestamp();
        check(original.clone(cow));
        auto middle = timestamp();
        check(original.clone(full, true));
        auto finish = timestamp();
        check(cow.resolve(base) == original.resolve(base));
        check(full.resolve(base) != original.resolve(base));
        serial::write("[bench] mib=");
        serial::decimal(mib);
        serial::write(" cow_cycles=");
        serial::decimal(middle - start);
        serial::write(" full_cycles=");
        serial::decimal(finish - middle);
        serial::write("\n");
        cow.destroy();
        full.destroy();
        original.destroy();
    }
}
}

void selftest(bool measure) {
    auto baseline = stats();
    stress();
    check(stats().free == baseline.free);
    serial::write("[mm] slab objects=100000 leaked_frames=0\n");
    exercise_cow();
    check(stats().free == baseline.free && stats().shared == baseline.shared);
    serial::write("[mm] COW fault=1 rollback=ok leaked_frames=0\n");
    if (measure) {
        benchmark(1);
        benchmark(4);
        benchmark(8);
        benchmark(32);
        check(stats().free == baseline.free && stats().shared == baseline.shared);
    }
}
}
