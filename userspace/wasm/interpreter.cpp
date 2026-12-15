#include "interpreter.hpp"

namespace wasm {
namespace {
struct Reader {
    const uint8_t* p;
    uint32_t left;
    bool bad = false;
    uint8_t byte() {
        if (!left) { bad = true; return 0; }
        --left;
        return *p++;
    }
    Reader take(uint32_t n) {
        if (n > left) {
            bad = true;
            return {p, 0, true};
        }
        auto* first = p;
        p += n;
        left -= n;
        return {first, n};
    }
    uint32_t leb(bool sign = false) {
        uint32_t value = 0;
        for (unsigned shift = 0; shift <= 28; shift += 7) {
            uint32_t b = byte();
            if (shift == 28 && (sign ? (b > 7 && b < 120) : b > 15)) bad = true;
            value |= (b & 0x7f) << shift;
            if (!(b & 128)) {
                if (sign && shift < 28 && (b & 64)) value |= UINT32_MAX << (shift + 7);
                return value;
            }
        }
        bad = true;
        return 0;
    }
    template<unsigned N> bool name(const char (&text)[N]) {
        auto n = leb();
        auto bytes = take(n);
        return !bad && n == N - 1 && !__builtin_memcmp(bytes.p, text, n);
    }
    bool signature(unsigned params) {
        if (byte() != 0x60 || leb() != params) return false;
        for (unsigned i = 0; i < params; ++i) if (byte() != 0x7f) return false;
        return leb() == 1 && byte() == 0x7f;
    }
};

struct Program {
    Reader code[3]{};
    uint32_t memory_size = 0;
    bool parse(Reader r, uint8_t* memory) {
        if (r.left < 8 || __builtin_memcmp(r.p, "\0asm\1\0\0\0", 8)) return false;
        r.take(8);
        unsigned last = 0, seen = 0;
        while (r.left) {
            auto id = r.byte();
            auto section = r.take(r.leb());
            if (r.bad) return false;
            if (id == 0) continue;
            if (id <= last || id > 11) return false;
            last = id;
            seen |= 1u << id;
            switch (id) {
                case 1:
                    if (section.leb() != 3 || !section.signature(3) ||
                        !section.signature(1) || !section.signature(0))
                        return false;
                    break;
                case 2:
                    if (section.leb() != 1 || !section.name("aether") ||
                        !section.name("write") || section.byte() != 0 || section.leb()) return false;
                    break;
                case 3:
                    if (section.leb() != 3 || section.leb() != 1 ||
                        section.leb() != 2 || section.leb() != 2) return false;
                    break;
                case 5: {
                    if (section.leb() != 1 || section.byte() != 0) return false;
                    auto pages = section.leb();
                    if (!pages || pages > 2) return false;
                    memory_size = pages * 65536;
                    break;
                }
                case 6: // clang's mutable i32 stack pointer, inaccessible to this profile
                    if (section.leb() != 1 || section.byte() != 0x7f || section.byte() != 1 ||
                        section.byte() != 0x41) return false;
                    section.leb(true);
                    if (section.byte() != 0x0b) return false;
                    break;
                case 7:
                    if (section.leb() != 4 || !section.name("memory") || section.byte() != 2 ||
                        section.leb() || !section.name("run") || section.byte() != 0 ||
                        section.leb() != 1 || !section.name("value") || section.byte() != 0 ||
                        section.leb() != 2 || !section.name("increment") || section.byte() != 0 ||
                        section.leb() != 3) return false;
                    break;
                case 10:
                    if (section.leb() != 3) return false;
                    for (auto& body : code) body = section.take(section.leb());
                    break;
                case 11: {
                    auto count = section.leb();
                    if (count > 32) return false;
                    for (unsigned i = 0; i < count; ++i) {
                        if (section.leb() || section.byte() != 0x41) return false;
                        uint32_t offset = section.leb(true);
                        if (section.byte() != 0x0b) return false;
                        uint32_t size = section.leb();
                        auto data = section.take(size);
                        if (section.bad || offset > memory_size || size > memory_size - offset)
                            return false;
                        __builtin_memcpy(memory + offset, data.p, size);
                    }
                    break;
                }
                default: return false;
            }
            if (section.bad || section.left) return false;
        }
        constexpr unsigned required = (1 << 1) | (1 << 2) | (1 << 3) |
                                      (1 << 5) | (1 << 7) | (1 << 10);
        return !r.bad && (seen & required) == required;
    }

    Result evaluate(unsigned function, uint8_t* memory, Writer output,
                    int32_t& result, bool validating) const {
        Reader pc = code[function];
        uint32_t stack[64];
        unsigned sp = 0;
        if (pc.leb()) return Result::unsupported;
        while (pc.left && !pc.bad) {
            auto op = pc.byte();
            switch (op) {
                case 0x20: // local.get, the sole parameter is a sandbox-local handle
                    if (function || pc.leb() || sp == 64) return Result::trap;
                    stack[sp++] = 1;
                    break;
                case 0x41: // i32.const
                    if (sp == 64) return Result::trap;
                    stack[sp++] = pc.leb(true);
                    break;
                case 0x6a: case 0x6b: case 0x6c: {
                    if (sp < 2) return Result::trap;
                    auto right = stack[--sp];
                    auto& left = stack[sp - 1];
                    if (op == 0x6a) left += right;
                    if (op == 0x6b) left -= right;
                    if (op == 0x6c) left *= right;
                    break;
                }
                case 0x28: case 0x36: { // i32.load / i32.store
                    const bool storing = op == 0x36;
                    if (sp < (storing ? 2u : 1u) || pc.leb() > 2) return Result::trap;
                    uint32_t value = storing ? stack[--sp] : 0;
                    uint64_t address = uint64_t(stack[--sp]) + pc.leb();
                    if (pc.bad) return Result::malformed;
                    if (!validating) {
                        if (address + 4 > memory_size) return Result::trap;
                        if (storing) __builtin_memcpy(memory + address, &value, 4);
                        else __builtin_memcpy(&value, memory + address, 4);
                    }
                    if (!storing) stack[sp++] = value;
                    break;
                }
                case 0x10: { // call aether.write
                    if (function || pc.leb() || pc.bad || sp < 3) return Result::trap;
                    auto length = stack[--sp];
                    auto offset = stack[--sp];
                    auto handle = stack[--sp];
                    if (!validating) {
                        if (handle != 1 || !output) return Result::denied;
                        if (offset > memory_size || length > memory_size - offset || length > 256)
                            return Result::trap;
                    }
                    stack[sp++] = validating ? 0 : output(memory + offset, length);
                    break;
                }
                case 0x0b:
                    if (pc.left || sp != 1) return Result::malformed;
                    result = int32_t(stack[0]);
                    return Result::ok;
                default: return Result::unsupported;
            }
        }
        return Result::malformed;
    }
};
}

Result Instance::run(const uint8_t* module, uint32_t size, Writer writer, int32_t& result) {
    limit = 0;
    if (!module || size > 65536) return Result::malformed;
    __builtin_memset(memory, 0, sizeof(memory));
    Program program;
    if (!program.parse({module, size}, memory)) return Result::malformed;
    for (unsigned i = 0; i < 3; ++i) {
        auto status = program.evaluate(i, memory, nullptr, result, true);
        if (status != Result::ok) return status;
    }
    auto status = program.evaluate(0, memory, writer, result, false);
    if (status != Result::ok) return status;
    for (unsigned i = 0; i < 2; ++i) {
        functions[i] = program.code[i + 1].p;
        lengths[i] = program.code[i + 1].left;
    }
    limit = program.memory_size;
    return Result::ok;
}

Result Instance::counter(bool increment, int32_t& result) {
    if (!limit) return Result::denied;
    Program program;
    program.memory_size = limit;
    unsigned index = increment ? 1 : 0;
    program.code[index + 1] = {functions[index], lengths[index]};
    return program.evaluate(index + 1, memory, nullptr, result, false);
}
}
