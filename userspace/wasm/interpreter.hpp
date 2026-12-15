#pragma once
#include <stdint.h>

namespace wasm {
// A deliberately bounded WebAssembly profile. Only the host-supplied write
// import crosses the sandbox. Module addresses are offsets, never host pointers.
using Writer = int (*)(const uint8_t*, uint32_t);
enum class Result { ok, malformed, unsupported, trap, denied };
struct Instance {
    uint8_t memory[2 * 65536];
    // The host retains an immutable private copy of the module for these spans.
    const uint8_t* functions[2]{};
    uint32_t lengths[2]{}, limit = 0;
    Result counter(bool increment, int32_t& result);
    Result run(const uint8_t* module, uint32_t size, Writer writer, int32_t& result);
};
}
