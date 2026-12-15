#include "wasm/interpreter.hpp"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stddef.h>

namespace {
wasm::Instance vm;
unsigned calls;
int write_output(const uint8_t* text, uint32_t n) {
    ++calls;
    assert(n == 36 && !memcmp(text, "Hello from WebAssembly on AetherOS!\n", n));
    return n;
}
}

int main() {
    using wasm::Result;
    auto* f = fopen("build/demo.wasm", "rb");
    assert(f);
    uint8_t module[8192];
    unsigned count = fread(module, 1, sizeof(module), f);
    fclose(f);
    assert(count > 8 && count < sizeof(module));
    int32_t result = 0;
    assert(vm.run(module, count, nullptr, result) == Result::denied);
    assert(vm.run(module, count, write_output, result) == Result::ok);
    assert(result == 36 && calls == 1);
    assert(vm.counter(false, result) == Result::ok && result == 1);
    assert(vm.counter(true, result) == Result::ok && result == 2);
    assert(vm.counter(false, result) == Result::ok && result == 2);
    // An excessive effective address must trap even if a 32-bit sum would wrap.
    uint8_t overflow[] = {0, 0x41, 0x7f, 0x28, 2, 1, 0x0b};
    vm.functions[0] = overflow;
    vm.lengths[0] = sizeof(overflow);
    assert(vm.counter(false, result) == Result::trap);
    uint8_t bad_store[] = {0, 0x41, 0x7f, 0x41, 42, 0x36, 2, 1, 0x41, 1, 0x0b};
    vm.functions[1] = bad_store;
    vm.lengths[1] = sizeof(bad_store);
    assert(vm.counter(true, result) == Result::trap && vm.memory[0] == 0);
    module[0] = 'x';
    assert(vm.run(module, count, write_output, result) == Result::malformed);
    assert(vm.counter(false, result) == Result::denied);
    module[0] = 0;
    // Reject unknown imports, invalid handles and an excessive first section.
    for (unsigned i = 0; i + 6 < count; ++i) {
        if (!memcmp(module + i, "aether", 6)) {
            module[i] ^= 1;
            assert(vm.run(module, count, write_output, result) == Result::malformed);
            module[i] ^= 1;
        }
        if (module[i] == 0x20 && module[i + 1] == 0 && module[i + 2] == 0x41 && module[i + 3] == 0x80) {
            module[i] = 0x41;
            assert(vm.run(module, count, write_output, result) == Result::denied);
            module[i] = 0x20;
        }
    }
    for (unsigned i = 0; i < count; ++i) {
        vm.run(module, i, nullptr, result);
        module[i] ^= 0xff;
        vm.run(module, count, nullptr, result);
        module[i] ^= 0xff;
    }
    memset(module + 9, 0xff, 5);
    assert(vm.run(module, count, write_output, result) == Result::malformed);
    assert(calls == 1);
    puts("PASS WASM imports, malformed sections, truncation and mutations");
}
