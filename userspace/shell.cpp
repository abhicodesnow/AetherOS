#include "session.hpp"
#include "text.hpp"

namespace {
using namespace abi;
using namespace text;
constexpr unsigned normal = 0xd4dded, muted = 0x8596b2, cyan = 0x00f0ff;
constexpr unsigned purple = 0xb59aff, red = 0xff527e;
constexpr const char* roles[] = {"client", "server", "worker", "probe", "nx", "ro",
                                 "virtio-blk", "vfs", "wasm", "virtio-serial",
                                 "ps2", "aethershell", "compositor"};
constexpr const char* states[] = {"empty", "ready", "running", "send", "receive", "dead", "sleep"};
void emit(const char* message, unsigned color = normal) {
    Line line{};
    line.color = color;
    for (unsigned i = 0; i + 1 < sizeof(line.data) && message[i]; ++i)
        line.data[i] = message[i];
    sys::bus().output.push(line);
    sys::print(line.data);
    sys::print("\n");
}

char* trim(char* s) {
    while (*s == ' ') ++s;
    auto n = length(s);
    while (n && s[n - 1] == ' ') s[--n] = 0;
    return s;
}

char* stage(char*& input) {
    char* start = input;
    while (*input && *input != '|') ++input;
    if (*input) *input++ = 0;
    return trim(start);
}

bool pipeline(char* tail, Metrics& metrics) {
    unsigned rows[24], count = metrics.tasks;
    for (unsigned i = 0; i < count; ++i) rows[i] = i;
    while (*tail) {
        const char* filter = stage(tail);
        if (prefix(filter, "where ")) {
            filter += 6;
            unsigned dest = 0;
            for (unsigned i = 0; i < count; ++i) {
                auto p = metrics.process[rows[i]];
                bool keep;
                if (prefix(filter, "state=")) keep = equal(filter + 6, states[p.state]);
                else if (prefix(filter, "name=")) keep = equal(filter + 5, roles[p.role]);
                else if (prefix(filter, "cpu=") && length(filter) == 5)
                    keep = filter[4] == '0' + int(p.core);
                else return false;
                if (keep) rows[dest++] = rows[i];
            }
            count = dest;
        } else if (equal(filter, "sort cpu") || equal(filter, "sort pid")) {
            auto key = [&](unsigned i) {
                return filter[5] == 'c' ? metrics.process[i].core : i;
            };
            for (unsigned i = 1; i < count; ++i) {
                auto id = rows[i], j = i;
                while (j && key(rows[j - 1]) > key(id)) {
                    rows[j] = rows[j - 1];
                    --j;
                }
                rows[j] = id;
            }
        } else if (equal(filter, "count") && !*tail) {
            emit(String{}.num(count).add(count == 1 ? " process" : " processes").data, cyan);
            return true;
        } else return false;
    }
    emit("PID   SERVICE           CPU   STATE", muted);
    for (unsigned i = 0; i < count; ++i) {
        auto p = metrics.process[rows[i]];
        emit(String{}.num(rows[i]+1, 2).pad(6).add(roles[p.role]).pad(24)
             .num(p.core).pad(30).add(states[p.state]).data);
    }
    return true;
}

struct Command { const char* name; Action action; };
constexpr Command actions[] = {
    {"run", Action::run}, {"snapshot", Action::snapshot}, {"rewind", Action::rewind},
    {"increment", Action::increment}, {"crash", Action::crash},
    {"rewind 1", Action::first}, {"rewind 2", Action::second},
    {"rewind 3", Action::third}, {"rewind 4", Action::fourth}
};

bool authorized(const char* name) {
    Metrics metrics;
    if (equal(name, "ps") || equal(name, "memory") || equal(name, "status"))
        return sys::metrics(metrics);
    if (!__atomic_load_n(&sys::bus().running, __ATOMIC_ACQUIRE)) return false;
    if (equal(name, "rewind") && !__atomic_load_n(&sys::bus().checkpoint_id, __ATOMIC_ACQUIRE))
        return false;
    for (auto& action : actions)
        if (equal(action.name, name) && action.action != Action::crash) return true;
    return false;
}

void execute_command(char* line) {
    auto* name = stage(line);
    if (!equal(name, "ps") && *line) return emit("Only ps emits process records.", red);
    if (equal(name, "bench frames")) {
        __atomic_store_n(&sys::bus().benchmark, 1, __ATOMIC_RELEASE);
        return emit("Measuring 120 frames in each mode...", muted);
    }
    if (prefix(name, "fault ")) {
        auto target = name + 6;
        Word role = 0;
        if (equal(target, "input")) role = Word(Role::input);
        else if (equal(target, "serial")) role = Word(Role::serial);
        else if (equal(target, "wasm")) role = Word(Role::wasm);
        else if (!equal(target, "disk")) return emit("Unknown fault target.", red);
        if (sys::call(Call::driver_fault, supervisor, role))
            return emit("Service unavailable or busy. Try again when idle.", red);
        return emit("Fault requested. Supervisor standing by.", red);
    }
    if (equal(name, "help")) {
        emit("ps | where cpu=0 | sort pid    memory    status", cyan);
        emit("run   snapshot   increment   rewind   crash");
        emit("intent <request>    yes / no    F12   clear");
        return;
    }
    for (auto& action : actions) {
        if (!equal(name, action.name)) continue;
        if (action.action == Action::crash && !authorized("rewind"))
            return emit("Create a snapshot before testing a crash.", red);
        if (!sys::bus().actions.push(action.action)) emit("Runtime queue is full.", red);
        return;
    }
    Metrics m{};
    if (!sys::metrics(m)) return emit("Telemetry access denied.", red);
    if (equal(name, "ps")) {
        if (!pipeline(line, m)) emit("Try ps | where cpu=0 | sort pid", red);
    } else if (equal(name, "memory")) {
        emit(String{}.num(m.free).add(" free / ").num(m.total)
             .add(" frames   ").num(m.shared).add(" shared").data, cyan);
    } else if (equal(name, "status")) {
        emit(String{}.num(m.cores).add(" CPUs   ").num(m.tasks).add(" tasks   ")
             .num(m.messages).add(" messages   ").num(m.faults).add(" COW faults").data, cyan);
    } else emit("Unknown command. Type help for commands.", red);
}
}

void shell_server() {
    if (!sys::connect()) sys::exit();
    auto& io = sys::bus();
    Text pending{};
    bool waiting = false;
    uint32_t sequence = 0;
    Word deadline = 0;
    emit("AetherShell ready. Type help for commands.", cyan);
    for (;;) {
        Line result;
        while (io.results.pop(result)) {
            result.data[sizeof(result.data) - 1] = 0;
            emit(result.data, result.color);
        }
        Text item;
        while (io.plans.pop(item)) {
            item.data[127] = 0;
            if (!waiting || item.id != sequence) continue;
            waiting = false;
            if (!authorized(item.data)) {
                emit("No permitted plan for that request.", red);
                continue;
            }
            pending = item;
            emit(String{}.add("Preview  ").add(pending.data).add("    Confirm? [yes/no]").data, purple);
            deadline = sys::now() + 3000;
        }
        if ((waiting || pending.data[0]) && sys::now() > deadline) {
            emit("Intent expired. No action taken.", muted);
            pending = {};
            waiting = false;
        }
        while (io.commands.pop(item)) {
            item.data[127] = 0;
            char* line = trim(item.data);
            if (!*line) continue;
            emit(String{}.add("> ").add(line).data, normal);
            if (pending.data[0]) {
                if (equal(line, "yes") && authorized(pending.data)) execute_command(pending.data);
                else emit("Plan cancelled.", muted);
                pending = {};
            } else if (waiting) {
                if (equal(line, "no")) waiting = false;
                else emit("Waiting for the intent bridge.", muted);
            } else if (prefix(line, "intent ")) {
                Text question{};
                question.id = ++sequence;
                __builtin_memcpy(question.data, line + 7, length(line + 7));
                waiting = io.queries.push(question);
                deadline = sys::now() + 1200;
                emit(waiting ? "Checking request..." : "Intent queue full.", purple);
            } else execute_command(line);
        }
        sys::sleep(2);
    }
}
