#include "session.hpp"
#include "virtio.hpp"

namespace {
using namespace virtio;
Queue rx, tx;
constexpr unsigned receive = 0x8000, transmit = 0xc000;
WorkspacePacket packet;

bool attach(Word dma) {
    if (!dma || !rx.init(dma, 0, 0) || !tx.init(dma, 1, 0x4000)) return false;
    rx.descriptors[0] = {dma + receive, sizeof(packet.data), 2, 0};
    return out(18, 1, 7) && rx.submit(0);
}
}

void serial_server() {
    if (!sys::connect()) sys::exit();
    auto dma = begin();
    if (!attach(dma)) {
        sys::print("[serial] VirtIO console unavailable\n");
        sys::exit();
    }
    sys::print("[serial] intent bridge online\n");
    auto* input_bytes = reinterpret_cast<char*>(dma_va + receive);
    auto* output_bytes = reinterpret_cast<char*>(dma_va + transmit);
    Text line{};
    char expected[10]{};
    uint32_t pending = 0;
    unsigned pos = 0;
    bool waiting = false, overflow = false;
    bool held = false;
    unsigned burst=0;
    for (;;) {
        Completion done{};
        if (tx.poll(done)) waiting = false;
        Text query;
        if (!waiting && sys::bus().queries.pop(query)) {
            pending = query.id;
            for (int i = 0; i < 8; ++i)
                expected[i] = "0123456789abcdef"[(pending >> (28 - i*4)) & 15];
            expected[8] = ' ';
            __builtin_memcpy(output_bytes, "\nAE1 ", 5);
            __builtin_memcpy(output_bytes + 5, expected, 9);
            unsigned n = 14;
            for (unsigned i = 0; i < sizeof(query.data) && query.data[i]; ++i)
                output_bytes[n++] = query.data[i];
            output_bytes[n++] = '\n';
            tx.descriptors[0] = {dma + transmit, n, 0, 0};
            waiting = tx.submit(0);
        } else if (!waiting) {
            WorkspaceCommand item;
            if (sys::bus().requests.pop(item)) {
                __builtin_memcpy(output_bytes, "\nAW ", 4);
                unsigned n=4;
                for (char c : item.text) {
                    if (!c || c<' ' || c>'~') break;
                    output_bytes[n++]=c;
                }
                output_bytes[n++]='\n';
                tx.descriptors[0]={dma+transmit,n,0,0};
                waiting=tx.submit(0);
            }
        }
        if (!held && rx.poll(done)) {
            if (done.id || done.bytes > sizeof(packet.data)) sys::exit();
            packet.size=done.bytes;
            __builtin_memcpy(packet.data,input_bytes,done.bytes);
            held=true;
            for (unsigned i = 0; i < done.bytes; ++i) {
                auto c = input_bytes[i];
                if (c == '\n') {
                    if (!overflow && pos > 9 && pending && !__builtin_memcmp(line.data, expected, 9)) {
                        __builtin_memmove(line.data, line.data + 9, pos - 8);
                        line.id = pending;
                        sys::bus().plans.push(line);
                        pending = 0;
                    }
                    line = {};
                    pos = 0;
                    overflow = false;
                } else if (pos + 1 < sizeof(line.data) && c >= 32 && c < 127) {
                    line.data[pos++] = c;
                } else overflow = true;
            }
        }
        // Keep the descriptor until the compositor has room. A dropped
        // fragment would corrupt the rest of a browser frame.
        if (held && sys::bus().incoming.push(packet)) {
            held=false;
            rx.submit(0);
            // Drain consecutive chunks of a browser frame without a 10 ms
            // sleep per descriptor. Back off when the ring fills or goes idle.
            if (packet.size==sizeof(packet.data) && ++burst<16) {
                sys::call(Call::yield);
                continue;
            }
        }
        burst=0;
        sys::sleep();
    }
}
