#include <aether/surface.hpp>
#include <limine.h>
#include <aether/session.hpp>
#include "arch/x86_64/pci.hpp"
#include "scheduler.hpp"
#include "elf.hpp"
#include "ipc/endpoint.hpp"
#include "arch/x86_64/cpu.hpp"
#include "arch/x86_64/smp.hpp"
#include "sync/lock.hpp"

namespace sched {
namespace {
using namespace abi;
using cap::Type;
sync::TicketLock serial_lock;
cap::Object output{Type::console, 0, 0};
cap::Object harness{Type::test, 0, 0};
mm::Phys bulk[shared_pages];
cap::Object shared_page{Type::frame, Word(bulk), 0};
ipc::Endpoint endpoint;
cap::Object port{Type::endpoint, uint64_t(&endpoint), 0};
ipc::Endpoint filesystem;
cap::Object file_port{Type::endpoint, Word(&filesystem), 0};
mm::Phys file_pages[shared_pages];
cap::Object file_region{Type::frame, Word(file_pages), 0};
pci::Device block;
cap::Object block_io{Type::device, Word(&block), 0};
mm::Phys bus_frames[session_pages];
mm::Phys surface_frames[surface_pages];
cap::Object canvas{Type::frame, Word(surface_frames), 0, surface_pages};
cap::Object bus{Type::frame, Word(bus_frames), 0, session_pages};
cap::Object monitor{Type::telemetry, 0, 0};
cap::Object recovery{Type::supervisor, 0, 0};
cap::Object keyboard{Type::input, 0, 0};
cap::Object video{Type::display, 0, 0};
Screen screen;
pci::Device bridge;
cap::Object bridge_io{Type::device, Word(&bridge), 0};
uint64_t busy[cpu::max_cores];
bool service_mode;
uint64_t boot_epoch;
unsigned restarts;
uint64_t last_restart_us;
uint64_t last_address, last_vector, last_role;
bool disk_inflight, disk_error;
Task tasks[24];
cap::Object controls[24];
unsigned used;
bool test_mode;
uint32_t workers;
unsigned isolated;
uint64_t preemptions;

struct RunQueue {
    Queue ready[3];
    Task* current = nullptr;
    Task* sleeping = nullptr;

    void wake() {
        auto time = cpu::local_ticks(cpu::index());
        auto** link = &sleeping;
        while (*link) {
            auto* task = *link;
            if (time >= task->deadline) {
                *link = task->next;
                enqueue(*task);
            } else {
                link = &task->next;
            }
        }
    }

    void enqueue(Task& task) {
        task.state = State::ready;
        ready[task.priority].push(task);
    }

    void select() {
        for (;;) {
            wake();
            for (auto& queue : ready) {
                if (auto* target = queue.pop()) {
                    current = target;
                    target->state = State::running;
                    target->memory.activate();
                    target->fpu.restore();
                    return;
                }
            }
            // A nested timer while idle only acknowledges the local APIC.
            asm volatile("sti; hlt; cli" : : : "memory");
        }
    }
};
RunQueue queues[cpu::max_cores];

void spawn(Role role, unsigned core, Word argument) {
    if (used == 24) panic("task limit");
    unsigned id = used++;
    auto& task = tasks[id];
    if (!load_program(task.memory, task.registers, role == Role::desktop)) panic("user ELF load failed");
    if (role == Role::client && argument == 1000000) {
        // Give the benchmark a populated private working set in addition to its ELF and stack.
        for (unsigned i = 0; i < 1024; ++i) {
            auto pa = mm::allocate();
            if (!pa || !task.memory.map(0x20000000 + i * mm::page, pa, mm::Access::write))
                panic("benchmark working set unavailable");
            *mm::direct<unsigned>(pa) = i;
        }
    }
    task.role = role;
    task.core = core;
    task.priority = (role == Role::input || role == Role::disk) ? 0 : 1;
    task.registers.rdi = Word(role);
    task.registers.rsi = argument;
    controls[id] = {Type::process, Word(&task), 0};
    task.caps.seed(console, output, write);
    task.caps.seed(checkpoint, controls[id], read | write);
    if (role == Role::client || role == Role::server) {
        task.caps.seed(channel, port, read | write);
        if (test_mode) task.caps.seed(test, harness, write);
    }
    if (role == Role::client) task.caps.seed(memory, shared_page, read | write | grant | revoke);
    if (role == Role::disk || (role == Role::vfs && block.base)) {
        task.caps.seed(channel, port, read | write);
        task.caps.seed(memory, shared_page, read | write);
    }
    if (role == Role::disk) task.caps.seed(device, block_io, read | write);
    if (role == Role::vfs || role == Role::wasm) {
        task.caps.seed(files, file_port, read | write);
        task.caps.seed(file_memory, file_region, read | write);
    }
    if (role == Role::wasm && test_mode) task.caps.seed(test, harness, write);
    if (service_mode && !test_mode && role >= Role::wasm)
        task.caps.seed(session, bus, read | write);
    if (!test_mode && (role == Role::wasm || role == Role::desktop))
        task.caps.seed(surface, canvas, role == Role::desktop ? read : read | write);
    if (role == Role::input) {
        task.caps.seed(input, keyboard, read | write);
        asm volatile("cli" : : : "memory");
        cpu::enable_input();
        asm volatile("sti" : : : "memory");
    }
    if (role == Role::shell) task.caps.seed(supervisor, recovery, write);
    if (role == Role::serial) task.caps.seed(device, bridge_io, read | write);
    if (role == Role::desktop) task.caps.seed(display, video, write);
    if (role == Role::desktop || role == Role::shell)
        task.caps.seed(telemetry, monitor, read);
    queues[core].enqueue(task);
}

[[noreturn]] void dispatch() {
    asm volatile("cli" : : : "memory");
    auto& q = queues[cpu::index()];
    q.select();
    enter_user(&q.current->registers);
}

void terminate(Task& task) {
    task.state = State::dead;
    mm::kernel_space.activate();
    task.memory.destroy();
    while (task.depth) task.history[--task.depth].memory.destroy();
}

bool checkpoint_task(Task& task) {
    mm::Space saved;
    if (!task.memory.clone(saved)) return false;
    if (task.depth == 4) {
        task.history[0].memory.destroy();
        for (unsigned i = 1; i < 4; ++i) task.history[i-1] = task.history[i];
        --task.depth;
    }
    auto& entry = task.history[task.depth++];
    entry.memory = saved;
    entry.fpu.save();
    entry.registers = task.registers;
    entry.registers.rax = restored;
    return true;
}

bool rewind_task(Task& task, Word number = 0) {
    if (!task.depth || number > task.depth) return false;
    if (!number) number = task.depth;
    while (task.depth > number) task.history[--task.depth].memory.destroy();
    auto& entry = task.history[--task.depth];
    entry.memory.activate();
    task.memory.destroy();
    task.memory = entry.memory;
    entry.memory.root = 0;
    entry.fpu.restore();
    task.registers = entry.registers;
    return true;
}

void report(const InterruptFrame& r) {
    if (service_mode) {
        if (r.rsi || restarts != 1) panic("service validation failed");
        serial::write("[services] disk, VFS, WASM passed\n");
        cpu::test_exit(0x10);
    }
    if (r.rsi || isolated != 7 || !preemptions || endpoint.delivered != 2 * (r.r10 + 1024))
        panic("Ring 3 validation failed");
    auto start = cpu::ticks();
    while (__atomic_load_n(&workers, __ATOMIC_ACQUIRE) + 1 < cpu::count()) {
        if (cpu::ticks() - start > 100) panic("SMP worker timeout");
        asm volatile("sti; hlt; cli" : : : "memory");
    }
    serial::write("[sched] ring3 preemptions=");
    serial::decimal(preemptions);
    serial::write(" workers=");
    serial::decimal(workers);
    serial::write("\n[ipc] bytes=4096 rounds=1024 cycles=");
    serial::decimal(r.r8);
    serial::write("\n[ipc] bytes=64 rounds=");
    serial::decimal(r.r10);
    serial::write(" cycles=");
    serial::decimal(r.rdx);
    serial::write("\n");
    cpu::test_exit(0x10);
}

void syscall(RunQueue& q, Task& t) {
    auto& f = t.registers;
    const auto handle = f.rdi;
    const auto op = Call(f.rax);
    f.rax = denied;
    switch (op) {
        case Call::sleep:
            if (t.fault_at_sleep) {
                f.rip = 0;
                t.fault_at_sleep = false;
            }
            t.deadline = cpu::local_ticks(t.core) + 3*(f.rsi > 6000 ? 6000 : f.rsi);
            t.state = State::sleeping;
            t.next = q.sleeping;
            q.sleeping = &t;
            f.rax = 0;
            return;
        case Call::metrics: {
            if (!t.caps.require(handle, Type::telemetry, read)) return;
            auto frames = mm::stats();
            Metrics m{};
            m.uptime = cpu::ticks();
            m.epoch = boot_epoch + m.uptime / 100;
            m.tsc_per_ms = cpu::cycles_per_ms();
            m.restart_us = __atomic_load_n(&last_restart_us, __ATOMIC_RELAXED);
            m.fault_address = __atomic_load_n(&last_address, __ATOMIC_RELAXED);
            m.fault_vector = __atomic_load_n(&last_vector, __ATOMIC_RELAXED);
            m.restart_role = __atomic_load_n(&last_role, __ATOMIC_RELAXED);
            m.total = frames.total;
            m.free = frames.free;
            m.shared = frames.shared;
            m.faults = mm::cow_faults();
            m.messages = __atomic_load_n(&endpoint.delivered, __ATOMIC_RELAXED) +
                         __atomic_load_n(&filesystem.delivered, __ATOMIC_RELAXED);
            m.restarts = __atomic_load_n(&restarts, __ATOMIC_ACQUIRE);
            m.cores = cpu::count();
            m.tasks = used;
            for (unsigned i = 0; i < m.cores; ++i) {
                m.ticks[i] = cpu::local_ticks(i);
                m.busy[i] = __atomic_load_n(busy+i, __ATOMIC_RELAXED);
            }
            for (unsigned i = 0; i < m.tasks; ++i) {
                auto& task = tasks[i];
                m.process[i] = {uint32_t(task.role), uint32_t(task.state.load()), task.core};
            }
            mm::occupancy(m.occupancy, sizeof(m.occupancy));
            f.rax = t.memory.copy_out(f.rsi, &m, sizeof(m)) ? 0 : invalid;
            return;
        }
        case Call::screen: {
            if (!t.caps.require(handle, Type::display, write) || !video.value) return;
            if (!t.memory.copy_out(f.rsi, &screen, sizeof(screen))) return;
            auto size = Word(screen.pitch) * screen.height;
            for (Word offset = 0; offset < size; offset += mm::page)
                if (!t.memory.map_device(display_va + offset, video.value + offset)) return;
            f.rax = 0;
            return;
        }
        case Call::irq_ack:
            if (t.caps.require(handle, Type::input, write)) f.rax = cpu::acknowledge_input();
            return;
        case Call::wait_frame:
            if (!t.caps.require(handle, Type::display, write)) return;
            t.deadline = (cpu::local_ticks(t.core) / 5 + 1) * 5;
            t.state = State::sleeping;
            t.next = q.sleeping;
            q.sleeping = &t;
            f.rax = 0;
            return;
        case Call::driver_fault: {
            if (!t.caps.require(handle, Type::supervisor, write)) return;
            // The other services poll from sleep on this CPU. Only redirect a
            // suspended frame, without disturbing its queue or an active request.
            if (f.rsi) {
                f.rax = invalid;
                for (unsigned i = 0; i < used; ++i) {
                    auto& target = tasks[i];
                    if (target.core != t.core || Word(target.role) != f.rsi ||
                        target.state.load() == State::dead || (target.role != Role::serial &&
                        target.role != Role::input && target.role != Role::wasm)) continue;
                    if (target.state.load() == State::sleeping) target.registers.rip = 0;
                    else target.fault_at_sleep = true;
                    f.rax = 0;
                    break;
                }
                return;
            }
            auto* disk = endpoint.receivers.head;
            if (!disk || disk->role != Role::disk) { f.rax = invalid; return; }
            endpoint.receivers.pop();
            disk->registers.rax = 0;
            disk->registers.rdx = 2;
            q.enqueue(*disk);
            f.rax = 0;
            return;
        }
        case Call::input:
            if (t.caps.require(handle, Type::input, read) && (cpu::in8(0x3fd) & 1))
                f.rax = cpu::in8(0x3f8);
            return;
        case Call::ps2:
            if (!t.caps.require(handle, Type::input, read | write)) return;
            if (f.rsi != 0x60 && f.rsi != 0x64) return;
            if (f.rdx == 0) f.rax = cpu::in8(f.rsi);
            else if (f.rdx == 1) {
                if (f.rsi == 0x64 && f.r10 != 0x20 && f.r10 != 0x60 &&
                    f.r10 != 0xa8 && f.r10 != 0xd4) return;
                cpu::out8(f.rsi, f.r10);
                f.rax = 0;
            }
            return;
        case Call::yield:
            f.rax = 0;
            q.enqueue(t);
            return;
        case Call::ticks:
            f.rax = cpu::ticks();
            return;
        case Call::print: {
            if (!t.caps.require(handle, Type::console, write)) return;
            char buffer[257]{};
            if (f.rdx > 256 || !t.memory.copy_in(buffer, f.rsi, f.rdx)) {
                f.rax = invalid;
                return;
            }
            sync::Guard guard(serial_lock);
            serial::write(buffer);
            f.rax = f.rdx;
            return;
        }
        case Call::port_in:
        case Call::port_out:
        case Call::dma: {
            auto* io = t.caps.require(handle, Type::device, op == Call::port_in ? read : write);
            if (!io) return;
            auto& dev = *reinterpret_cast<pci::Device*>(io->value);
            if (op != Call::dma) {
                f.rax = pci::access(dev, op == Call::port_out, f.rsi, f.rdx, f.r10);
                return;
            }
            for (unsigned i = 0; i < 16; ++i) {
                auto pa = dev.dma + i * mm::page;
                mm::retain(pa);
                if (!t.memory.map(dma_va + i * mm::page, pa, mm::Access::write, true)) {
                    mm::release(pa);
                    f.rax = invalid;
                    return;
                }
            }
            f.rax = dev.dma;
            return;
        }
        case Call::map: {
            if (f.rdx != read && f.rdx != write) return;
            auto* frame = t.caps.require(handle, Type::frame, read | f.rdx);
            if (!frame) return;
            if (f.r10 >= frame->length) return;
            auto physical = reinterpret_cast<mm::Phys*>(frame->value)[f.r10];
            mm::retain(physical);
            if (!t.memory.map(f.rsi, physical,
                               f.rdx == write ? mm::Access::write : mm::Access::read, true)) {
                mm::release(physical);
                f.rax = invalid;
                return;
            }
            f.rax = 0;
            return;
        }
        case Call::send:
        case Call::receive: {
            bool sending = op == Call::send;
            auto* obj = t.caps.require(handle, Type::endpoint, sending ? write : read);
            if (!obj) return;
            if (sending && f.rsi && !t.caps.derive(f.rsi, t.attached)) return;
            auto& ep = *reinterpret_cast<ipc::Endpoint*>(obj->value);
            if (disk_error && &ep == &endpoint && t.role == Role::vfs && !sending) {
                disk_error = false;
                f.rax = disconnected;
                return;
            }
            auto* peer = ep.match(t, sending);
            if (service_mode && &ep == &endpoint && peer)
                disk_inflight = (sending ? peer : &t)->role == Role::disk;
            if (peer) q.enqueue(*peer);
            return;
        }
        case Call::drop:
            if (t.caps.drop(handle)) f.rax = 0;
            return;
        case Call::revoke:
            if (t.caps.revoke(handle)) f.rax = 0;
            return;
        case Call::history:
        case Call::checkpoint:
        case Call::rewind: {
            auto* object = t.caps.require(handle, Type::process, write);
            if (!object || object->value != Word(&t)) return;
            if (op == Call::checkpoint) f.rax = checkpoint_task(t) ? 0 : exhausted;
            else if (op == Call::history) f.rax = t.depth;
            else if (!rewind_task(t, f.rsi)) f.rax = invalid;
            return;
        }
        case Call::exit:
            if (t.role == Role::worker) __atomic_fetch_add(&workers, 1, __ATOMIC_RELEASE);
            terminate(t);
            return;
        case Call::finish:
            if (t.caps.require(handle, Type::test, write)) report(f);
            return;
    }
}
}

void interrupt(InterruptFrame& frame, uint64_t address) {
    auto& q = queues[cpu::index()];
    auto& t = *q.current;
    t.registers = frame;
    if (frame.vector == cpu::timer_vector) {
        __atomic_add_fetch(busy + cpu::index(), 1, __ATOMIC_RELAXED);
        if (!cpu::index()) ++preemptions;
        q.enqueue(t);
    } else if (frame.vector == 0x100 && frame.rip < mm::user_end) {
        syscall(q, t);
    } else {
        {
            sync::Guard guard(serial_lock);
            serial::write("[isolated] user exception=");
            serial::decimal(frame.vector);
            serial::write(" rip=");
            serial::hex(frame.rip);
            serial::write(" address=");
            serial::hex(address);
            serial::write("\n");
        }
        if (t.role == Role::wasm && rewind_task(t)) {
            frame = t.registers;
            return;
        }
        const char* service = t.role == Role::disk ? "disk" :
                              t.role == Role::serial ? "serial" :
                              t.role == Role::input ? "input" :
                              t.role == Role::wasm && !test_mode ? "wasm" : nullptr;
        if (service && cpu::ticks() - t.last_attempt > 100) t.consecutive = 0;
        if (service && t.consecutive < 3) {
            ++t.consecutive;
            t.last_attempt = cpu::ticks();
            const auto start = cpu::cycles();
            if (t.role == Role::disk && disk_inflight) {
                // The disk accepted a request but never replied. Return an error
                // instead of replaying a possibly completed disk write.
                auto* waiter = endpoint.receivers.pop();
                if (waiter) {
                    waiter->registers.rax = disconnected;
                    q.enqueue(*waiter);
                } else disk_error = true;
                disk_inflight = false;
            }
            t.fault_at_sleep = false;
            terminate(t);
            if (!load_program(t.memory, t.registers, false)) {
                serial::write("[supervisor] insufficient memory for restart\n");
                q.select();
                frame = q.current->registers;
                return;
            }
            t.registers.rdi = Word(t.role);
            t.registers.rsi = t.role == Role::disk;
            t.state = State::running;
            t.memory.activate();
            t.fpu = {};
            t.fpu.restore();
            auto us = (cpu::cycles()-start)*1000/cpu::cycles_per_ms();
            __atomic_store_n(&last_restart_us, us, __ATOMIC_RELAXED);
            __atomic_store_n(&last_address, frame.vector == 14 ? address : frame.rip, __ATOMIC_RELAXED);
            __atomic_store_n(&last_vector, frame.vector, __ATOMIC_RELAXED);
            __atomic_store_n(&last_role, Word(t.role), __ATOMIC_RELAXED);
            __atomic_add_fetch(&restarts, 1, __ATOMIC_RELEASE);
            frame = t.registers;
            sync::Guard guard(serial_lock);
            serial::write("[supervisor] ");
            serial::write(service);
            serial::write(" restarted us=");
            serial::decimal(us);
            serial::write("\n");
            return;
        }
        if (test_mode) {
            if (frame.vector != 14) panic("unexpected user exception");
            if (t.role == Role::isolation && !address && frame.error == 4) isolated |= 1;
            else if (t.role == Role::nx && frame.error == 21) isolated |= 2;
            else if (t.role == Role::readonly && address == 0x400000 && frame.error == 7) isolated |= 4;
            else panic("unexpected user page fault");
        }
        terminate(t);
    }
    if (t.state.load() != State::running) {
        t.fpu.save();
        q.select();
    }
    frame = q.current->registers;
}

void framebuffer(const limine_framebuffer& fb) {
    if (fb.bpp != 32 || fb.red_mask_shift != 16 || fb.green_mask_shift != 8 ||
        fb.blue_mask_shift != 0 || fb.width > 4096 || fb.height > 2160 ||
        fb.pitch < fb.width * 4 || fb.pitch > 32768 || Word(fb.address) & mm::page_mask)
        return;
    video.value = Word(fb.address) - mm::direct_base;
    screen = {uint32_t(fb.width), uint32_t(fb.height), uint32_t(fb.pitch)};
}

[[noreturn]] void services(bool testing, uint64_t epoch) {
    boot_epoch = epoch;
    service_mode = true;
    test_mode = testing;
    block = pci::discover(0x1001);
    if (testing && !block.base) panic("VirtIO block PCI function missing");
    for (unsigned i = 0; i < shared_pages; ++i) {
        bulk[i] = mm::allocate();
        file_pages[i] = mm::allocate();
        if (!bulk[i] || !file_pages[i]) panic("no service shared frames");
    }
    if (block.base) spawn(Role::disk, 0, testing ? 0 : 1);
    spawn(Role::vfs, 0, block.base != 0);
    spawn(Role::wasm, 0, testing);
    if (!testing) {
        for (auto& frame : surface_frames) {
            frame = mm::allocate();
            if (!frame) panic("surface frame unavailable");
        }
        for (auto& frame : bus_frames) {
            frame = mm::allocate();
            if (!frame) panic("session frames unavailable");
        }
        bridge = pci::discover(0x1003);
        if (bridge.base) spawn(Role::serial, 0, 0);
        spawn(Role::input, 0, 0);
        spawn(Role::shell, 0, 0);
        if (video.value) spawn(Role::desktop, cpu::count() > 1 ? 1 : 0, 0);
        cpu::release_cores(dispatch);
    }
    dispatch();
}

[[noreturn]] void start(bool testing, bool benchmark) {
    test_mode = testing;
    for (auto& frame : bulk) {
        frame = mm::allocate();
        if (!frame) panic("no IPC frame");
    }
    for (unsigned id = 1; id < cpu::count(); ++id) spawn(Role::worker, id, 0);
    auto rounds = benchmark ? 1000000 : 1024;
    spawn(Role::client, 0, rounds);
    spawn(Role::server, 0, rounds);
    spawn(Role::isolation, 0, 0);
    spawn(Role::nx, 0, 0);
    spawn(Role::readonly, 0, 0);
    serial::write("[sched] launching Ring 3\n");
    cpu::release_cores(dispatch);
    dispatch();
}
}
