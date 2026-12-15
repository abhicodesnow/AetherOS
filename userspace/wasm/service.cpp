#include "session.hpp"
#include "text.hpp"

bool run_demo();
namespace {
using namespace abi;
volatile unsigned counter;
void result(const char* message, uint32_t color = 0x00f0ff) {
    Line reply{};
    reply.color = color;
    for (unsigned i = 0; i < sizeof(reply.data) - 1 && message[i]; ++i)
        reply.data[i] = message[i];
    sys::bus().results.push(reply);
}
void update() {
    __atomic_store_n(&sys::bus().revision, counter, __ATOMIC_RELEASE);
}
}

void runtime_server() {
    if (!sys::connect()) sys::exit();
    auto& bus = sys::bus();
    if (!run_demo()) {
        result("Disk-backed WASM failed to start.", 0xff527e);
        sys::exit();
    }
    result("Hello from WebAssembly on AetherOS!", 0xb59aff);
    counter = 1;
    update();
    __atomic_store_n(&bus.running, 1, __ATOMIC_RELEASE);
    for (;;) {
        Action action;
        if (!bus.actions.pop(action)) { sys::sleep(2); continue; }
        switch (action) {
            case Action::run:
                if (run_demo()) result("Hello from WebAssembly on AetherOS!", 0xb59aff);
                else result("WASM module rejected.", 0xff527e);
                break;
            case Action::increment:
                counter = counter + 1;
                update();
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
