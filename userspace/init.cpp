void desktop_server();
void runtime_server();
void shell_server();
void input_server();
void serial_server();
bool run_demo();
#include <aether/vfs.hpp>
void vfs_server(bool disk_present);
void disk_server(unsigned long);
#include "system.hpp"
#include "text.hpp"
#include <aether/ring.hpp>

namespace {
using namespace abi;
using sys::call;
using sys::exchange;
struct Block { Word words[512]; };
using Queue = Ring<Block, 2>;
static_assert(sizeof(Queue) <= shared_pages * 4096);
auto* const ring = reinterpret_cast<Queue*>(shared_va);

void check(bool result) {
    if (!result) {
        sys::print("[user] assertion failed\n");
        call(Call::finish, test, 1);
        __builtin_trap();
    }
}

Word cycles() {
    uint32_t a, d;
    asm volatile("lfence; rdtsc; lfence" : "=a"(a), "=d"(d) : : "memory");
    return Word(a) | (Word(d) << 32);
}

void client(Word rounds) {
    check(call(Call::map, 0xffffffff, shared_va, write) == denied);
    for (Word i = 0; i < shared_pages; ++i)
        check(call(Call::map, memory, shared_va + 4096*i, write, i) == 0);
    check(call(Call::map, memory, shared_va + 4096, execute) == denied);
    uint16_t ss;
    asm volatile("mov %%ss, %0" : "=r"(ss));
    check(ss == 0x1b);
    Word epoch = call(Call::ticks);
    while (Word(call(Call::ticks)) == epoch) asm volatile("pause");
    Message m{};
    m.transfer = memory | (Word(execute) << 32);
    check(exchange(Call::send, channel, m) == denied);
    m.transfer = memory | (Word(read | write) << 32);
    Block block{};
    auto bulk_start = cycles();
    for (Word i = 0; i < 1024; ++i) {
        block.words[0] = i;
        block.words[511] = ~i;
        check(ring->push(block));
        check(exchange(Call::send, channel, m) == 0);
        check(exchange(Call::receive, channel, m) == 0);
        check(ring->pop(block) && block.words[0] == ~i && block.words[511] == i);
    }
    auto bulk_elapsed = cycles() - bulk_start;
    check(call(Call::revoke, memory) == 0);

    const bool measure = rounds == 1000000;
    auto* pages = reinterpret_cast<volatile unsigned*>(0x20000000);
    for (unsigned trial = 0; trial < (measure ? 5u : 1u); ++trial) {
        volatile Word state = 99;
        if (measure) {
            // Re-establish writable mappings after each rewind, outside the timer.
            for (unsigned i = 0; i < 1024; ++i) pages[i * 1024] = i;
        }
        auto before = cycles();
        auto result = call(Call::checkpoint, checkpoint);
        auto ticks = cycles() - before;
        if (result == 0) {
            if (measure) {
                sys::print(text::String{}.add("[snapshot] private_mib=4 cycles=").num(ticks).add('\n').data);
                pages[1023 * 1024] = 0;
            }
            state = 88;
            call(Call::rewind, checkpoint);
            check(false);
        }
        check(result == restored && state == 99);
        if (measure) check(pages[1023 * 1024] == 1023);
    }
    sys::print("[user] checkpoint registers+stack restored\n");
    auto start = cycles();
    for (Word i = 0; i < rounds; ++i) {
        for (Word j = 0; j < 8; ++j) m.data[j] = i * 8 + j;
        check(exchange(Call::send, channel, m) == 0);
        check(exchange(Call::receive, channel, m) == 0);
        for (Word j = 0; j < 8; ++j) check(m.data[j] == ~(i * 8 + j));
    }
    auto elapsed = cycles() - start;
    call(Call::finish, test, 0, elapsed, rounds, bulk_elapsed);
    sys::exit();
}

void server(Word rounds) {
    Message m{};
    check(exchange(Call::receive, channel, m) == 0);
    const auto token = m.transfer;
    check(token && call(Call::revoke, token) == denied);
    for (Word i = 0; i < shared_pages; ++i)
        check(call(Call::map, token, shared_va + 4096*i, write, i) == 0);
    m.transfer = 0;
    Block block;
    for (Word i = 0; i < 1024; ++i) {
        if (i) check(exchange(Call::receive, channel, m) == 0);
        check(ring->pop(block) && block.words[0] == i && block.words[511] == ~i);
        block.words[0] = ~i;
        block.words[511] = i;
        check(ring->push(block));
        check(exchange(Call::send, channel, m) == 0);
    }
    for (Word i = 0; i < rounds; ++i) {
        check(exchange(Call::receive, channel, m) == 0);
        if (!i) {
            check(call(Call::map, token, shared_va + 4 * 4096, read) == denied);
            sys::print("[user] IPC grant, attenuation, revocation and shared ring ok\n");
        }
        for (auto& word : m.data) word = ~word;
        check(exchange(Call::send, channel, m) == 0);
    }
    sys::exit();
}
}

extern "C" void user_main(abi::Role role, abi::Word rounds) {
    if (role == abi::Role::shell) shell_server();
    if (role == abi::Role::desktop) desktop_server();
    if (role == abi::Role::input) input_server();
    if (role == abi::Role::serial) serial_server();
    if (role == abi::Role::disk) disk_server(rounds);
    if (role == abi::Role::vfs) vfs_server(rounds != 0);
    if (role == abi::Role::wasm) {
        check(vfs::map_buffer());
        if (!rounds) runtime_server();
        auto* data = reinterpret_cast<unsigned char*>(files_va);
        for (unsigned i = 0; i < 1100; ++i) data[i] = i;
        check(vfs::request("/disk/CHECK.BIN", true, 1100) == 1100);
        check(vfs::request("/ram/CHECK.BIN", true, 1100) == 1100);
        __builtin_memset(data, 0, 1100);
        check(vfs::request("/ram/CHECK.BIN") == 1100);
        for (unsigned i = 0; i < 1100; ++i) check(data[i] == (i & 255));
        __builtin_memset(data, 0, 1100);
        check(vfs::request("/disk/CHECK.BIN") == 1100);
        for (unsigned i = 0; i < 1100; ++i) check(data[i] == (i & 255));
        check(vfs::request("/disk/../demo.was") < 0);
        check(vfs::request("/disk/DEMO.WAS", true, 1) < 0);
        check(vfs::request("/disk/CHECK.BIN", true, 33) == 33);
        check(vfs::request("/disk/CHECK.BIN") == 33);
        check(run_demo());
        call(Call::finish, test, 0);
    }
    if (role == abi::Role::client) client(rounds);
    if (role == abi::Role::server) server(rounds);
    if (role == abi::Role::isolation) {
        asm volatile("mov (%%rax), %%rax" : : "a"(0) : "memory");
    }
    if (role == abi::Role::nx) {
        asm volatile("jmp *%%rsp" : : : "memory");
    }
    if (role == abi::Role::readonly) {
        asm volatile("movb $0, (%%rax)" : : "a"(0x400000) : "memory");
    }
    if (role == abi::Role::worker) {
        sys::print("[user] secondary core online\n");
    }
    sys::exit();
}
