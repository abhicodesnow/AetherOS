#pragma once
#include "system.hpp"
namespace vfs {
constexpr unsigned maximum = abi::shared_pages * 4096;
inline bool map_buffer() {
    using namespace abi;
    for (unsigned i = 0; i < shared_pages; ++i)
        if (sys::call(Call::map, file_memory, files_va + i * 4096, write, i)) return false;
    return true;
}
inline int request(const char* path, bool writing = false, unsigned length = 0) {
    using namespace abi;
    Message m{{writing, length}, 0};
    auto* text = reinterpret_cast<char*>(&m.data[2]);
    for (unsigned i = 0; path[i]; ++i) {
        if (i >= 47) return -1;
        text[i] = path[i];
    }
    if (sys::exchange(Call::send, files, m) || sys::exchange(Call::receive, files, m)) return -1;
    return int(m.data[0]);
}
}
