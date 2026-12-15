#pragma once
#include <stdint.h>

namespace abi {
using Word = uint64_t;
using Handle = uint32_t;
enum Rights : uint32_t {
    read = 1, write = 2, execute = 4, grant = 8, revoke = 16
};
enum class Call : Word {
    yield, send, receive, drop, revoke, map, checkpoint, rewind,
    print, ticks, finish, exit
};
enum class Role : Word { client, server, worker, isolation, nx, readonly, watcher };
enum Error : int64_t { denied = -1, invalid = -2, exhausted = -3, disconnected = -4 };
struct Message {
    Word data[8];
    Word transfer; // outgoing handle | rights << 32, incoming handle or zero
};
constexpr Handle console = 1, channel = 2, memory = 3, checkpoint = 4, test = 5;
constexpr Word shared_va = 0x10000000;
constexpr Word shared_pages = 3;
constexpr Word restored = 1;
}
