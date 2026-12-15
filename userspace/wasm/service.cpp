#include <aether/vfs.hpp>
#include "surface.hpp"
#include "session.hpp"
#include "text.hpp"

bool run_demo();
bool module_counter(bool increment, unsigned& value);
namespace {
using namespace abi;
unsigned counter;
Surface* canvas;

void paint(unsigned value) {
    auto seq = __atomic_load_n(&canvas->sequence, __ATOMIC_ACQUIRE);
    unsigned slot = ((seq/2)+1) & 1;
    __atomic_store_n(&canvas->sequence, seq+1, __ATOMIC_RELEASE);
    for (unsigned y = 0; y < surface_h; ++y) {
        for (unsigned x = 0; x < surface_w; ++x) {
            // A Julia set whose orbit changes with the checkpointed value.
            float u = (int(x)-160)/87.f, v = (int(y)-80)/87.f;
            float real = -.79f + (value%9)*.009f;
            float imag = .12f + (value%7)*.014f;
            unsigned n = 0;
            while (n < 64 && u*u + v*v <= 4.f) {
                float next = u*u-v*v + real;
                v = 2.f*u*v + imag;
                u = next;
                ++n;
            }
            constexpr unsigned palette[] = {0x080e20,0x0c1430,0x101d42,0x152a57,
                0x203b79,0x284c9d,0x365fc8,0x5763d4,0x7962ed,0x9b83fa,
                0xb9adff,0xc3deff,0x8ef2ff,0x42deff,0x2396df,0x1462ab};
            unsigned color = n == 64 ? 0x080d20 : palette[n%16];
            __atomic_store_n(&canvas->pixels[slot][y][x],color,__ATOMIC_RELAXED);
        }
    }
    __atomic_store_n(&canvas->sequence,seq+2,__ATOMIC_RELEASE);
}
void result(const char* message, uint32_t color = 0x00f0ff) {
    Line reply{};
    reply.color = color;
    for (unsigned i = 0; i < sizeof(reply.data) - 1 && message[i]; ++i)
        reply.data[i] = message[i];
    sys::bus().results.push(reply);
}
void update(bool increment = false) {
    if (!module_counter(increment, counter)) {
        result("WASM counter trapped.", 0xff527e);
        __builtin_trap();
    }
    paint(counter);
    __atomic_store_n(&sys::bus().revision, counter, __ATOMIC_RELEASE);
}
}

// The runtime owns the existing VFS endpoint. The desktop can request only
// this document. The release/acquire handshake transfers the buffer ownership.
static void service_note(NoteMailbox& mailbox) {
    auto op = __atomic_load_n(&mailbox.op, __ATOMIC_ACQUIRE);
    if (op != load_note && op != save_note) return;
    auto* bytes = reinterpret_cast<char*>(files_va);
    NoteOp response = failed;
    if (op == load_note) {
        auto n = vfs::request("/disk/NOTES.TXT");
        if (n < 0) {
            mailbox.bytes[0] = 0;
            response = vfs::request("/disk/DEMO.WAS") > 0 ? loaded : temporary;
        } else if (unsigned(n) < sizeof(mailbox.bytes)) {
            __builtin_memcpy(mailbox.bytes, bytes, n);
            mailbox.bytes[n] = 0;
            response = loaded;
        }
    } else {
        unsigned n = 0;
        while (n < sizeof(mailbox.bytes) && mailbox.bytes[n]) ++n;
        if (n < sizeof(mailbox.bytes)) {
            __builtin_memcpy(bytes, mailbox.bytes, n);
            if (vfs::request("/disk/NOTES.TXT", true, n) == int(n)) response = saved;
        }
    }
    __atomic_store_n(&mailbox.op, response, __ATOMIC_RELEASE);
}

// The same VFS owner serializes settings and notebook requests. Do not
// overwrite a file from an unknown version or publish partial records.
static void service_appearance(Session& bus) {
    auto state=bus.read_config_state();
    constexpr auto path="/disk/DESKTOP.CFG";
    auto* bytes=reinterpret_cast<char*>(files_va);
    if (state==ConfigState::startup) {
        int n=vfs::request(path);
        auto result=ConfigState::ready;
        if (n<0) {
            if (vfs::request("/disk/DEMO.WAS")<=0) result=ConfigState::unavailable;
        } else {
            Appearance record{};
            if (n==sizeof(record)) __builtin_memcpy(&record,bytes,sizeof(record));
            if (record.valid()) bus.appearance=record;
            else result=ConfigState::unavailable;
        }
        bus.publish_config(result);
    } else if (state==ConfigState::pending) {
        auto record=bus.appearance;
        __builtin_memcpy(bytes,&record,sizeof(record));
        bool ok=record.valid() && vfs::request(path,true,sizeof(record))==sizeof(record);
        bus.publish_config(ok?ConfigState::complete:ConfigState::error);
    }
}

void runtime_server() {
    if (!sys::connect()) sys::exit();
    canvas = sys::map_surface(true);
    if (!canvas) sys::exit();
    auto& bus = sys::bus();
    if (!run_demo()) {
        result("Disk-backed WASM failed to start.", 0xff527e);
        sys::exit();
    }
    result("Hello from WebAssembly on AetherOS!", 0xb59aff);
    update();
    service_appearance(bus);
    __atomic_store_n(&bus.running, 1, __ATOMIC_RELEASE);
    for (;;) {
        service_note(bus.note);
        service_appearance(bus);
        Action action;
        if (!bus.actions.pop(action)) { sys::sleep(2); continue; }
        switch (action) {
            case Action::run:
                if (run_demo()) {
                    update();
                    result("Hello from WebAssembly on AetherOS!", 0xb59aff);
                }
                else result("WASM module rejected.", 0xff527e);
                break;
            case Action::increment:
                update(true);
                result(text::String{}.add("Runtime counter = ").num(counter).data);
                break;
            case Action::snapshot: {
                auto previous = sys::call(Call::history, checkpoint);
                auto status = sys::call(Call::checkpoint, checkpoint);
                auto count = sys::call(Call::history, checkpoint);
                if (status == restored) {
                    __atomic_add_fetch(&bus.rewinds, 1, __ATOMIC_RELEASE);
                    __atomic_store_n(&bus.checkpoint_id, count, __ATOMIC_RELEASE);
                    update();
                    result(text::String{}.add("State restored. Counter = ").num(counter).data);
                } else if (!status) {
                    if (previous == 4) {
                        for (int i = 0; i < 3; ++i) {
                            auto time = __atomic_load_n(bus.snapshot_time+i+1, __ATOMIC_ACQUIRE);
                            __atomic_store_n(bus.snapshot_time+i, time, __ATOMIC_RELEASE);
                        }
                    }
                    __atomic_store_n(bus.snapshot_time+count-1, sys::now(), __ATOMIC_RELEASE);
                    __atomic_store_n(&bus.checkpoint_id, count, __ATOMIC_RELEASE);
                    // The fifth save changes the timeline without changing its size.
                    __atomic_add_fetch(&bus.saves, 1, __ATOMIC_RELEASE);
                    result(text::String{}.add("Snapshot saved. Counter = ").num(counter).data);
                } else result("Snapshot failed.", 0xff527e);
                break;
            }
            case Action::first:
            case Action::second:
            case Action::third:
            case Action::fourth:
            case Action::rewind:
                sys::call(Call::rewind, checkpoint,
                          action == Action::rewind ? 0 : unsigned(action) - unsigned(Action::first) + 1);
                result("No checkpoint to restore.", 0xff527e);
                break;
            case Action::crash:
                if (__atomic_load_n(&bus.checkpoint_id, __ATOMIC_ACQUIRE)) {
                    result("Runtime fault. Restoring checkpoint...", 0xff527e);
                    __builtin_trap();
                }
                break;
        }
    }
}
