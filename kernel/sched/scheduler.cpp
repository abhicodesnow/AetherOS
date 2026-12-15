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
bool service_mode;
unsigned restarts;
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

    void enqueue(Task& task) {
        task.state = State::ready;
        ready[task.priority].push(task);
    }

    void select() {
        for (;;) {
            for (auto& queue : ready) {
                if (auto* target = queue.pop()) {
                    current = target;
                    target->state = State::running;
                    target->memory.activate();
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
    if (!load_program(task.memory, task.registers)) panic("user ELF load failed");
    task.role = role;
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
    if (role == Role::disk || role == Role::vfs) {
        task.caps.seed(channel, port, read | write);
        task.caps.seed(memory, shared_page, read | write);
    }
    if (role == Role::disk) task.caps.seed(device, block_io, read | write);
    if (role == Role::vfs || role == Role::wasm) {
        task.caps.seed(files, file_port, read | write);
        task.caps.seed(file_memory, file_region, read | write);
    }
    if (role == Role::wasm && test_mode) task.caps.seed(test, harness, write);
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
    task.snapshot.destroy();
}

bool checkpoint_task(Task& task) {
    mm::Space saved;
    if (!task.memory.clone(saved)) return false;
    task.snapshot.destroy();
    task.snapshot = saved;
    task.saved = task.registers;
    task.saved.rax = restored;
    return true;
}

bool rewind_task(Task& task) {
    if (!task.snapshot.root) return false;
    task.snapshot.activate();
    task.memory.destroy();
    task.memory = task.snapshot;
    task.snapshot.root = 0;
    task.registers = task.saved;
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
            if (f.r10 >= shared_pages) return;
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
            auto* peer = ep.match(t, sending);
            if (peer) q.enqueue(*peer);
            return;
        }
        case Call::drop:
            if (t.caps.drop(handle)) f.rax = 0;
            return;
        case Call::revoke:
            if (t.caps.revoke(handle)) f.rax = 0;
            return;
        case Call::checkpoint:
        case Call::rewind: {
            auto* object = t.caps.require(handle, Type::process, write);
            if (!object || object->value != Word(&t)) return;
            if (op == Call::checkpoint) f.rax = checkpoint_task(t) ? 0 : exhausted;
            else if (!rewind_task(t)) f.rax = invalid;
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
        if (t.role == Role::disk && restarts < 3) {
            auto start = cpu::ticks();
            terminate(t);
            ++restarts;
            if (!load_program(t.memory, t.registers)) panic("driver restart failed");
            t.registers.rdi = Word(t.role);
            t.registers.rsi = restarts;
            t.state = State::running;
            t.memory.activate();
            frame = t.registers;
            serial::write("[supervisor] disk restarted ticks=");
            serial::decimal(cpu::ticks() - start);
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
    if (t.state != State::running) q.select();
    frame = q.current->registers;
}

[[noreturn]] void services(bool testing) {
    service_mode = true;
    test_mode = testing;
    block = pci::discover(0x1001);
    if (!block.base) panic("VirtIO block PCI function missing");
    for (unsigned i = 0; i < shared_pages; ++i) {
        bulk[i] = mm::allocate();
        file_pages[i] = mm::allocate();
        if (!bulk[i] || !file_pages[i]) panic("no service shared frames");
    }
    spawn(Role::disk, 0, testing ? 0 : 1);
    spawn(Role::vfs, 0, 0);
    spawn(Role::wasm, 0, testing);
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
