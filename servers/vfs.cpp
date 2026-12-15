#include "system.hpp"
#include <aether/vfs.hpp>

namespace {
using namespace abi;
auto* const sector = reinterpret_cast<uint8_t*>(shared_va);
auto* const buffer = reinterpret_cast<uint8_t*>(files_va);

template<typename T>
T get(unsigned offset) {
    T v;
    __builtin_memcpy(&v, sector + offset, sizeof(v));
    return v;
}

template<typename T>
void put(unsigned offset, T value) {
    __builtin_memcpy(sector + offset, &value, sizeof(value));
}

bool disk(uint32_t lba, bool writing = false) {
    Message msg{{writing, lba}, 0};
    return sys::exchange(Call::send, channel, msg) == 0 &&
           sys::exchange(Call::receive, channel, msg) == 0 && msg.data[0] == 0;
}

struct FAT32 {
    uint32_t start, size, data, root, limit;
    static constexpr uint32_t eoc = 0x0fffffff;

    bool valid(uint32_t c) const { return c >= 2 && c < limit; }
    uint32_t lba(uint32_t c) const { return data + c - 2; }
    bool mount() {
        if (!disk(0) || get<uint16_t>(510) != 0xaa55 || get<uint16_t>(11) != 512 ||
            sector[13] != 1 || sector[16] != 2 || get<uint16_t>(17)) return false;
        start = get<uint16_t>(14);
        size = get<uint32_t>(36);
        root = get<uint32_t>(44);
        auto total = get<uint32_t>(32);
        if (start < 1 || !size || size > 0x1fffff || total <= start + 2 * size) return false;
        data = start + 2 * size;
        limit = total - data + 2;
        return limit <= size * 128 && valid(root);
    }

    bool next(uint32_t c, uint32_t& value) {
        if (!valid(c) || !disk(start + c / 128)) return false;
        value = get<uint32_t>((c % 128) * 4) & eoc;
        return true;
    }

    bool link(uint32_t c, uint32_t target) {
        if (!valid(c) || !disk(start + c / 128)) return false;
        put((c % 128) * 4, target);
        return disk(start + c / 128, true) && disk(start + size + c / 128, true);
    }

    // The generated volume has a single 16-entry root cluster and 8.3 names.
    int find(const char* name, bool create) {
        if (!disk(lba(root))) return -1;
        int free_slot = -1;
        for (int i = 0; i < 512; i += 32) {
            if (!sector[i] || sector[i] == 0xe5) {
                if (free_slot < 0) free_slot = i;
                if (!sector[i]) break;
            } else if (!(sector[i + 11] & 0x18) && !__builtin_memcmp(name, sector + i, 11)) {
                return i;
            }
        }
        if (!create || free_slot < 0) return -1;
        __builtin_memset(sector + free_slot, 0, 32);
        return free_slot;
    }
    uint32_t first(unsigned slot) {
        return (uint32_t(get<uint16_t>(slot + 20)) << 16) | get<uint16_t>(slot + 26);
    }

    int load(const char* name) {
        int pos = find(name, false);
        if (pos < 0) return -1;
        uint32_t length = get<uint32_t>(pos + 28);
        if (length > vfs::maximum) return -1;
        uint32_t c = first(pos);
        for (unsigned i = 0; i < length; i += 512) {
            if (!valid(c) || c == root || !disk(lba(c))) return -1;
            __builtin_memcpy(buffer + i, sector, length - i > 512 ? 512 : length - i);
            if (i + 512 < length && !next(c, c)) return -1;
        }
        return length;
    }

    int save(const char* name, uint32_t length) {
        if (length > vfs::maximum) return -1;
        int pos = find(name, true);
        if (pos < 0) return -1;
        auto old = first(pos);
        constexpr unsigned max_chain = vfs::maximum / 512;
        uint32_t fresh[max_chain];
        unsigned n = (length + 511) / 512, found = 0;
        // Stage data in free clusters before replacing the directory entry.
        for (uint32_t c = 2; c < limit && found < n; ++c) {
            uint32_t value;
            if (!next(c, value)) return -1;
            if (!value && c != root) fresh[found++] = c;
        }
        if (found != n) return -1;
        for (unsigned i = 0; i < n; ++i) {
            auto remaining = length - i * 512;
            __builtin_memset(sector, 0, 512);
            __builtin_memcpy(sector, buffer + i * 512, remaining < 512 ? remaining : 512);
            if (!disk(lba(fresh[i]), true)) return -1;
        }
        for (unsigned i = 0; i < n; ++i)
            if (!link(fresh[i], i + 1 < n ? fresh[i + 1] : eoc)) return -1;
        if (!disk(lba(root))) return -1;
        __builtin_memset(sector + pos, 0, 32);
        __builtin_memcpy(sector + pos, name, 11);
        sector[pos + 11] = 0x20;
        const auto initial = n ? fresh[0] : 0;
        put<uint16_t>(pos + 20, initial >> 16);
        put<uint16_t>(pos + 26, initial);
        put(pos + 28, length);
        if (!disk(lba(root), true)) return -1;
        for (unsigned i = 0; valid(old) && i < max_chain; ++i) {
            uint32_t tail;
            if (old == root || !next(old, tail) || !link(old, 0)) return -1;
            old = tail;
        }
        return length;
    }
};

struct RamFile {
    char name[12];
    unsigned length;
    uint8_t bytes[vfs::maximum];
};
RamFile ram[8];
FAT32 volume;
bool mounted;
extern "C" const uint8_t embedded_demo[], embedded_demo_end[];

bool name83(const char* text, char* out) {
    __builtin_memset(out, ' ', 11);
    unsigned i = 0;
    bool ext = false;
    for (; *text; ++text) {
        auto ch = *text;
        if (ch == '.' && !ext && i) {
            ext = true;
            i = 8;
            continue;
        }
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        if (i >= (ext ? 11u : 8u) || !((ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') || ch == '_' || ch == '-')) return false;
        out[i++] = ch;
    }
    return i && (!ext || i > 8);
}

int request(const char* path, bool writing, Word size) {
    if (size > vfs::maximum) return -1;
    char name[12]{};
    if (!__builtin_memcmp(path, "/disk/", 6) && name83(path + 6, name)) {
        if (!mounted) return -1;
        if (writing && !__builtin_memcmp(name, "DEMO    WAS", 11)) return -1;
        return writing ? volume.save(name, size) : volume.load(name);
    }
    if (__builtin_memcmp(path, "/ram/", 5) || !name83(path + 5, name)) return -1;
    for (auto& file : ram) {
        if (writing && !file.name[0]) __builtin_memcpy(file.name, name, 11);
        if (__builtin_memcmp(file.name, name, 11)) continue;
        if (writing) {
            file.length = size;
            __builtin_memcpy(file.bytes, buffer, size);
        } else {
            __builtin_memcpy(buffer, file.bytes, file.length);
        }
        return file.length;
    }
    return -1;
}
}

void vfs_server(bool disk_present) {
    if (!vfs::map_buffer()) sys::exit();
    mounted = disk_present && !sys::call(Call::map, memory, shared_va, write) && volume.mount();
    if (mounted) {
        sys::print("[vfs] mounted /disk FAT32 and /ram RamFS\n");
    } else {
        auto length = Word(embedded_demo_end) - Word(embedded_demo);
        if (length > vfs::maximum) sys::exit();
        __builtin_memcpy(buffer, embedded_demo, length);
        if (request("/ram/DEMO.WAS", true, length) < 0) sys::exit();
        sys::print("[vfs] disk unavailable, using /ram/DEMO.WAS\n");
    }
    for (;;) {
        Message msg{};
        if (sys::exchange(Call::receive, files, msg)) sys::exit();
        char path[49]{};
        __builtin_memcpy(path, &msg.data[2], 48);
        auto result = request(path, msg.data[0] != 0, msg.data[1]);
        msg.data[0] = result;
        if (sys::exchange(Call::send, files, msg)) sys::exit();
    }
}
