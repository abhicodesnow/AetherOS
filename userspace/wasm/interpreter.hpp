#pragma once
#include <stdint.h>

namespace wasm {
// A deliberately bounded WebAssembly profile. Only the host-supplied write
// import crosses the sandbox. Module addresses are offsets, never host pointers.
using Writer = int (*)(const uint8_t*, uint32_t);
enum class Result { ok, malformed, unsupported, trap, denied };
struct Instance {
    uint8_t memory[2 * 65536];
    Result run(const uint8_t* module, uint32_t size, Writer writer, int32_t& result);
};
}
