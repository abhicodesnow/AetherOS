#include "interpreter.hpp"
#include <aether/vfs.hpp>
namespace {
wasm::Instance instance;
uint8_t module[vfs::maximum];
int write_console(const uint8_t* text, uint32_t length) {
    return sys::call(abi::Call::print, abi::console, uint64_t(text), length);
}
}

bool run_demo() {
    int length = vfs::request("/disk/DEMO.WAS");
    if (length < 0) length = vfs::request("/ram/DEMO.WAS");
    if (length < 8 || unsigned(length) > sizeof(module)) return false;
    // Copy the shared VFS response once so peers cannot race validation.
    __builtin_memcpy(module, reinterpret_cast<void*>(abi::files_va), length);
    int32_t result = 0;
    if (instance.run(module, length, nullptr, result) != wasm::Result::denied) return false;
    sys::print("[wasm] missing import capability denied\n");
    return instance.run(module, length, write_console, result) == wasm::Result::ok && result > 0;
}

bool module_counter(bool increment, unsigned& value) {
    int32_t result;
    if (instance.counter(increment, result) != wasm::Result::ok) return false;
    value = static_cast<unsigned>(result);
    return true;
}
