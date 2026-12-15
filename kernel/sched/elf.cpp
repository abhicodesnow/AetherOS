#include "elf.hpp"

namespace sched {
namespace {
extern "C" const uint8_t user_elf[], user_elf_end[];
mm::Phys zero;
struct Header {
    uint8_t ident[16];
    uint16_t type, machine;
    uint32_t version;
    uint64_t entry, programs, sections;
    uint32_t flags;
    uint16_t size, stride, count, rest[3];
};
struct Program {
    uint32_t type, flags;
    uint64_t offset, va, pa, filesz, memsz, align;
};
static_assert(sizeof(Header) == 64 && sizeof(Program) == 56);

bool load(mm::Space& space, InterruptFrame& initial, uint64_t size, bool compositor) {
    const auto& header = *reinterpret_cast<const Header*>(user_elf);
    if (size < sizeof(Header) || __builtin_memcmp(header.ident, "\177ELF\2\1\1", 7) ||
        header.type != 2 || header.machine != 62 || header.stride != sizeof(Program) ||
        header.programs > size || header.count > (size - header.programs) / sizeof(Program))
        return false;
    const auto* program = reinterpret_cast<const Program*>(user_elf + header.programs);
    for (unsigned i = 0; i < header.count; ++i) {
        const auto& p = program[i];
        if (p.type != 1 || !p.memsz) continue;
        if ((p.flags & 0x00100000) && !compositor) continue;
        if ((p.flags & 3) == 3 || !(p.flags & 4) || (p.va & mm::page_mask) ||
            p.filesz > p.memsz || p.offset > size || p.filesz > size - p.offset ||
            p.va >= mm::user_end || p.memsz > mm::user_end - p.va) return false;
        auto mode = (p.flags & 1) ? mm::Access::execute :
                    (p.flags & 2) ? mm::Access::write : mm::Access::read;
        for (uint64_t pos = 0; pos < p.memsz; pos += mm::page) {
            bool lazy = mode == mm::Access::write && pos >= p.filesz;
            if (lazy && !zero) zero = mm::allocate();
            auto frame = lazy ? zero : mm::allocate();
            if (!frame) return false;
            if (lazy) mm::retain(frame);
            if (!space.map(p.va + pos, frame, lazy ? mm::Access::zero : mode)) {
                mm::release(frame);
                return false;
            }
            if (pos < p.filesz) {
                auto n = p.filesz - pos;
                __builtin_memcpy(mm::direct(frame), user_elf + p.offset + pos,
                                 n > mm::page ? mm::page : n);
            }
        }
    }
    if (!space.resolve(header.entry, mm::Access::execute)) return false;
    constexpr uint64_t top = mm::user_end - mm::page;
    for (unsigned i = 1; i <= 16; ++i) {
        auto frame = mm::allocate();
        if (!frame) return false;
        if (!space.map(top - i * mm::page, frame, mm::Access::write)) {
            mm::release(frame);
            return false;
        }
    }
    initial = {};
    initial.cs = 0x23;
    initial.ss = 0x1b;
    initial.flags = 0x202;
    initial.rip = header.entry;
    initial.rsp = top;
    return true;
}
}

bool load_program(mm::Space& space, InterruptFrame& initial, bool compositor) {
    if (!space.create()) return false;
    if (load(space, initial, uint64_t(user_elf_end) - uint64_t(user_elf), compositor)) return true;
    space.destroy();
    return false;
}
}
