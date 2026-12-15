#include "space.hpp"
#include "arch/x86_64/cpu.hpp"

namespace mm {
Space kernel_space;
namespace {
using Entry = uint64_t;
constexpr Entry present = 1, writable = 2, user = 4, large = 128;
constexpr Entry copy_on_write = 1 << 9, shared = 1 << 10, device = 1 << 11;
constexpr Entry nx = 1ull << 63, address_mask = 0x000ffffffffff000;
constexpr unsigned shift(unsigned level) { return 12 + 9 * (level - 1); }
uint64_t faults;
extern "C" char text_begin[], rodata_begin[], data_begin[], kernel_end[];

Phys current() {
    Phys root;
    asm volatile("mov %%cr3, %0" : "=r"(root));
    return root & address_mask;
}

void invalidate(Phys root, uint64_t va) {
    if (current() == root) asm volatile("invlpg (%0)" : : "r"(va) : "memory");
}

Entry* table(Entry e) { return direct<Entry>(e & address_mask); }

Entry* walk(Phys root, uint64_t va, bool create) {
    auto* entries = table(root);
    for (unsigned level = 4; level > 1; --level) {
        auto& link = entries[(va >> shift(level)) & 511];
        if (!(link & present)) {
            if (!create) return nullptr;
            Phys frame = allocate();
            if (!frame) return nullptr;
            link = frame | present | writable | (va < user_end ? user : 0);
        }
        if (link & large) return nullptr;
        entries = table(link);
    }
    return entries + ((va >> 12) & 511);
}

void drop(Phys frame, unsigned level) {
    auto* entries = table(frame);
    for (unsigned i = 0; i < (level == 4 ? 256u : 512u); ++i) {
        Entry e = entries[i];
        if (!(e & present)) continue;
        if (level > 1) drop(e & address_mask, level - 1);
        else if (!(e & device)) release(e & address_mask);
    }
    release(frame);
}

// Clone page tables privately. Writable private leaves become read-only on
// both sides. Explicit IPC mappings keep their shared writes across snapshots.
bool duplicate(Entry* src, Entry* dst, unsigned level, bool eager) {
    for (unsigned i = 0; i < (level == 4 ? 256u : 512u); ++i) {
        auto& e = src[i];
        if (!(e & present)) continue;
        if (level > 1) {
            Phys child = allocate();
            if (!child) return false;
            dst[i] = child | present | writable | user;
            if (!duplicate(table(e), table(child), level - 1, eager)) return false;
        } else if (e & device) {
            dst[i] = e;
        } else if (eager && !(e & shared)) {
            Phys copy = allocate(false);
            if (!copy) return false;
            __builtin_memcpy(direct(copy), table(e), page);
            dst[i] = copy | (e & ~address_mask);
            if (e & copy_on_write) dst[i] = (dst[i] | writable) & ~copy_on_write;
        } else {
            if ((e & writable) && !(e & shared)) e = (e & ~writable) | copy_on_write;
            retain(e & address_mask);
            dst[i] = e;
        }
    }
    return true;
}

uint64_t cr4() {
    uint64_t value;
    asm volatile("mov %%cr4, %0" : "=r"(value));
    return value;
}

// Split bootloader huge pages only where the direct mapping aliases the
// kernel image. The original large-page PAT bit moves on the final split.
void readonly_alias(Phys physical) {
    auto va = direct_base + physical;
    auto* entries = table(kernel_space.root);
    // AP startup still executes inside Limine's HHDM. Copy the page-table
    // path before modifying it, including when the boot map uses 4 KiB pages.
    auto* original = table(current());
    for (unsigned level = 4; level > 1; --level) {
        Entry& link = entries[(va >> shift(level)) & 511];
        if (!(link & present)) panic("missing direct mapping");
        if (original) {
            auto inherited = original[(va >> shift(level)) & 511];
            if (inherited & large) {
                original = nullptr;
            } else {
                original = table(inherited);
                if (original == table(link)) {
                    auto copy = allocate(false);
                    if (!copy) panic("cannot copy boot mapping");
                    __builtin_memcpy(table(copy), original, page);
                    link = (link & ~address_mask) | copy;
                }
            }
        }
        if (link & large) {
            Phys child = allocate(false);
            if (!child) panic("cannot split direct mapping");
            const uint64_t stride = 1ull << shift(level - 1);
            Phys base = (link & address_mask) & ~(stride * 512 - 1);
            Entry flags = link & ~address_mask;
            if (level == 2) flags &= ~large;
            if (link & (1 << 12)) flags |= (level == 2 ? 1 << 7 : 1 << 12);
            for (unsigned i = 0; i < 512; ++i)
                table(child)[i] = (base + i * stride) | flags;
            link = child | present | writable | nx;
        }
        entries = table(link);
    }
    entries[(va >> 12) & 511] &= ~writable;
    asm volatile("invlpg (%0)" : : "r"(va) : "memory");
}
}

bool smap_enabled() { return cr4() & (1 << 21); }

void protect_cpu() {
    uint32_t a, b, c, d;
    asm volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0x80000001));
    if (!(d & (1 << 20))) panic("NX required");
    asm volatile("rdmsr" : "=a"(a), "=d"(d) : "c"(0xc0000080));
    asm volatile("wrmsr" : : "a"(a | (1 << 11)), "d"(d), "c"(0xc0000080) : "memory");
    uint64_t cr0;
    asm volatile("mov %%cr0, %0" : "=r"(cr0));
    asm volatile("mov %0, %%cr0" : : "r"(cr0 | (1 << 16)) : "memory");
    asm volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(7), "c"(0));
    uint64_t control = cr4();
    if (control & (1 << 12)) panic("four-level paging required");
    if (b & (1 << 7)) control |= 1 << 20;
    if (b & (1 << 20)) control |= 1 << 21;
    asm volatile("mov %0, %%cr4" : : "r"(control) : "memory");
}

void init_paging(Phys physical, uint64_t base) {
    protect_cpu();
    auto root = allocate();
    if (!root) panic("no memory for kernel PML4");
    kernel_space.root = root;
    auto* pml4 = table(root);
    // Keep firmware/device caching and the bootloader's HHDM coverage.
    // No inherited mapping can execute. Rebuild the kernel image separately.
    for (unsigned i = 256; i < 511; ++i) {
        auto link = table(current())[i];
        if (link & present) pml4[i] = (link | nx) & ~user;
    }
    for (uint64_t va = base; va < uint64_t(kernel_end); va += page) {
        auto* pte = walk(root, va, true);
        if (!pte) panic("kernel page table allocation failed");
        auto pa = physical + (va - base);
        bool code = va >= uint64_t(text_begin) && va < uint64_t(rodata_begin);
        bool data = va < uint64_t(text_begin) || va >= uint64_t(data_begin);
        *pte = pa | present | (code ? 0 : nx) | (data ? writable : 0);
        if (!data) readonly_alias(pa);
    }
    if ((direct_base & ((1ull << 39) - 1)) || direct_base >= heap_base)
        panic("unsupported HHDM placement");
    for (unsigned i = 0; i < (heap_base - direct_base) >> 39; ++i)
        pml4[((heap_base >> 39) & 511) + i] = pml4[((direct_base >> 39) & 511) + i];
    kernel_space.activate();
    serial::write("[mm] W^X NX WP");
    if (cr4() & (1 << 20)) serial::write(" SMEP");
    if (smap_enabled()) serial::write(" SMAP");
    serial::write("\n");
}

bool Space::create() {
    if (root) return false;
    root = allocate();
    if (!root) return false;
    __builtin_memcpy(table(root) + 256, table(kernel_space.root) + 256, page / 2);
    return true;
}

void Space::activate() const {
    asm volatile("mov %0, %%cr3" : : "r"(root) : "memory");
}

void Space::destroy() {
    if (!root) return;
    if (root == current() || root == kernel_space.root) panic("destroying active space");
    drop(root, 4);
    root = 0;
}

bool Space::map(uint64_t va, Phys frame, Access access, bool ipc) {
    if (!root || !va || va >= user_end || !frame || ((va | frame) & page_mask) ||
        (ipc && access == Access::execute)) return false;
    auto* leaf = walk(root, va, true);
    if (!leaf || (*leaf & present)) return false;
    *leaf = frame | present | user | (ipc ? shared : 0) |
            (access == Access::zero ? copy_on_write : 0) |
            (access == Access::write ? writable : 0) | (access == Access::execute ? 0 : nx);
    invalidate(root, va);
    return true;
}

bool Space::map_device(uint64_t va, Phys frame) {
    if (!root || !va || va >= user_end || !frame || ((va | frame) & page_mask)) return false;
    auto* leaf = walk(root, va, true);
    if (!leaf || (*leaf & present)) return false;
    // Retain the framebuffer cache policy selected by Limine.
    auto* entries = table(kernel_space.root);
    auto alias = direct_base + frame;
    Entry flags = 0;
    for (unsigned level = 4; level; --level) {
        auto e = entries[(alias >> shift(level)) & 511];
        if (!(e & present)) return false;
        if (level == 1 || (e & large)) {
            flags = e & 0x18;
            if (e & (level == 1 ? 128 : 4096)) flags |= 128;
            break;
        }
        entries = table(e);
    }
    *leaf = frame | present | user | writable | nx | device | flags;
    invalidate(root, va);
    return true;
}

bool Space::unmap(uint64_t va) {
    if (!root || va >= user_end || (va & page_mask)) return false;
    auto* leaf = walk(root, va, false);
    if (!leaf || !(*leaf & present)) return false;
    auto frame = *leaf & address_mask;
    bool managed = !(*leaf & device);
    *leaf = 0;
    invalidate(root, va);
    if (managed) release(frame);
    return true;
}

Phys Space::resolve(uint64_t va, Access required) const {
    if (!root || va >= user_end) return 0;
    auto* leaf = walk(root, va, false);
    if (!leaf || (*leaf & (present | user)) != (present | user)) return 0;
    if (required == Access::write && !(*leaf & writable)) return 0;
    if (required == Access::execute && (*leaf & nx)) return 0;
    return (*leaf & address_mask) | (va & page_mask);
}

bool Space::clone(Space& target, bool eager) {
    if (!root || !target.create()) return false;
    bool ok = duplicate(table(root), table(target.root), 4, eager);
    if (!eager && current() == root) activate();
    if (!ok) target.destroy();
    return ok;
}

bool Space::cow(uint64_t va) {
    if (!root || va >= user_end) return false;
    auto* leaf = walk(root, va, false);
    if (!leaf || !(*leaf & copy_on_write)) return false;
    Phys old = *leaf & address_mask;
    Phys next = old;
    if (references(old) > 1) {
        next = allocate(false);
        if (!next) return false;
        __builtin_memcpy(direct(next), direct(old), page);
    }
    *leaf = (*leaf & ~(address_mask | copy_on_write)) | next | writable;
    invalidate(root, va);
    if (old != next) release(old);
    return true;
}

bool handle_write_fault(uint64_t va, uint64_t error) {
    if ((error & ~4ull) != 3 || !Space{current()}.cow(va)) return false;
    __atomic_fetch_add(&faults, 1, __ATOMIC_RELAXED);
    return true;
}

uint64_t cow_faults() { return __atomic_load_n(&faults, __ATOMIC_RELAXED); }

bool Space::copy_in(void* dst, uint64_t src, uint64_t size) const {
    if (src >= user_end || size > user_end - src) return false;
    auto* out = static_cast<uint8_t*>(dst);
    while (size) {
        auto pa = resolve(src);
        if (!pa) return false;
        auto n = page - (src & page_mask);
        if (n > size) n = size;
        __builtin_memcpy(out, direct(pa), n);
        size -= n;
        src += n;
        out += n;
    }
    return true;
}

bool Space::copy_out(uint64_t dst, const void* src, uint64_t size) {
    if (dst >= user_end || size > user_end - dst) return false;
    auto* in = static_cast<const uint8_t*>(src);
    while (size) {
        auto pa = resolve(dst, Access::write);
        if (!pa && cow(dst)) pa = resolve(dst, Access::write);
        if (!pa) return false;
        auto n = page - (dst & page_mask);
        if (n > size) n = size;
        __builtin_memcpy(direct(pa), in, n);
        size -= n;
        dst += n;
        in += n;
    }
    return true;
}
}
