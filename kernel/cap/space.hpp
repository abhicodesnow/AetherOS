#pragma once
#include <aether/abi.hpp>

namespace cap {
enum class Type { endpoint, frame, console, process, test, device, display, telemetry, input, supervisor };
struct Object {
    Type type;
    uint64_t value;
    uint64_t epoch;
    unsigned length = abi::shared_pages;
};

struct Token {
    Object* object;
    uint64_t epoch;
    uint32_t rights;
    bool live() const { return object && object->epoch == epoch; }
};

// Authority resides entirely in this process-local table. Handles are an
// index plus a generation, never pointers supplied by a caller.
class Space {
    static constexpr unsigned capacity = 64;
    Token slots[capacity]{};
    uint32_t generations[capacity]{};
public:
    void seed(unsigned index, Object& object, uint32_t rights) {
        slots[index] = {&object, object.epoch, rights};
    }

    Token* lookup(uint64_t handle, uint32_t rights) {
        auto i = handle & 0xff;
        if (!i || i >= capacity || (handle >> 8) != generations[i]) return nullptr;
        auto& token = slots[i];
        return token.live() && (token.rights & rights) == rights ? &token : nullptr;
    }

    Object* require(uint64_t handle, Type type, uint32_t rights) {
        auto* slot = lookup(handle, rights);
        return slot && slot->object->type == type ? slot->object : nullptr;
    }

    bool derive(uint64_t descriptor, Token& child) {
        auto* source = lookup(uint32_t(descriptor), abi::grant);
        uint32_t rights = descriptor >> 32;
        if (!source || !rights || (rights & ~source->rights)) return false;
        child = {source->object, source->epoch, rights};
        return true;
    }

    abi::Handle accept(const Token& token) {
        if (!token.live()) return 0;
        for (unsigned i = 16; i < capacity; ++i) {
            if (slots[i].live() || generations[i] == 0xffffff) continue;
            slots[i] = token;
            return (++generations[i] << 8) | i;
        }
        return 0;
    }

    bool drop(uint64_t handle) {
        auto* slot = lookup(handle, 0);
        if (!slot) return false;
        *slot = {};
        return true;
    }

    bool revoke(uint64_t handle) {
        auto* slot = lookup(handle, abi::revoke);
        if (!slot) return false;
        slot->epoch = ++slot->object->epoch;
        return true;
    }
};
}
