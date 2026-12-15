#include "virtio.hpp"

namespace {
using namespace virtio;
struct Request {
    uint32_t operation, reserved;
    uint64_t sector;
    uint8_t data[512];
    uint8_t status;
};
Queue queue;
Word dma, sectors;

bool transfer(Word sector, bool writing) {
    if (sector >= sectors) return false;
    auto* request = reinterpret_cast<Request*>(dma_va + 0x4000);
    request->operation = writing ? 1 : 0;
    request->reserved = 0;
    request->sector = sector;
    request->status = 0xff;
    auto* bytes = reinterpret_cast<void*>(shared_va);
    if (writing) __builtin_memcpy(request->data, bytes, 512);
    auto base = dma + 0x4000;
    queue.descriptors[0] = {base, 16, 1, 1};
    queue.descriptors[1] = {base + 16, 512, uint16_t(writing ? 1 : 3), 2};
    queue.descriptors[2] = {base + 528, 1, 2, 0};
    if (!queue.submit(0)) return false;
    Completion done{};
    auto deadline = sys::call(Call::ticks) + 100;
    while (!queue.poll(done)) {
        if (sys::call(Call::ticks) > deadline) return false;
        asm volatile("pause");
    }
    if (done.id || request->status || done.bytes < (writing ? 1u : 513u)) return false;
    if (!writing) __builtin_memcpy(bytes, request->data, 512);
    return true;
}
}

void disk_server(abi::Word attempt) {
    if (!attempt) {
        sys::print("[driver] injecting disk fault\n");
        asm volatile("mov (%%rax), %%rdx" : : "a"(0) : "rdx", "memory");
    }
    dma = begin();
    if (!dma || !queue.init(dma, 0, 0) || !out(18, 1, 7) ||
        sys::call(Call::map, memory, shared_va, write)) {
        sys::print("[driver] failed to initialize block queue\n");
        sys::exit();
    }
    sectors = Word(in(20, 4)) | (Word(in(24, 4)) << 32);
    sys::print("[driver] VirtIO block online\n");
    for (;;) {
        Message m{};
        if (sys::exchange(Call::receive, channel, m)) sys::exit();
        if (m.data[0] == 2) {
            sys::print("[driver] disk fault requested\n");
            asm volatile("mov (%%rax), %%rdx" : : "a"(0) : "rdx", "memory");
        }
        bool ok = m.data[0] <= 1 && transfer(m.data[1], m.data[0]);
        m.data[0] = ok ? 0 : 1;
        if (sys::exchange(Call::send, channel, m)) sys::exit();
    }
}
