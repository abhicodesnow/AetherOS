#pragma once
#include "sched/task.hpp"

namespace ipc {
using namespace sched;
// Endpoints and their waiters are owned by one run queue. Interrupts are
// masked during dispatch, so a rendezvous requires no shared scheduler lock.
struct Endpoint {
    Queue senders, receivers;
    uint64_t delivered = 0;

    void transfer(Task& sender, Task& receiver) {
        auto& src = sender.registers;
        auto& dst = receiver.registers;
        auto token = sender.attached;
        sender.attached = {};
        auto handle = token.object ? receiver.caps.accept(token) : 0;
        if (token.object && !handle) {
            src.rax = dst.rax = token.live() ? abi::exhausted : abi::denied;
            return;
        }
        dst.rsi = handle;
        dst.rdx = src.rdx;
        dst.r10 = src.r10;
        dst.r8 = src.r8;
        dst.r9 = src.r9;
        dst.r12 = src.r12;
        dst.r13 = src.r13;
        dst.r14 = src.r14;
        dst.r15 = src.r15;
        src.rax = dst.rax = 0;
        __atomic_add_fetch(&delivered, 1, __ATOMIC_RELAXED);
    }

    Task* match(Task& caller, bool sending) {
        auto* peer = (sending ? receivers : senders).pop();
        if (peer) {
            if (sending) transfer(caller, *peer);
            else transfer(*peer, caller);
        } else {
            caller.state = sending ? State::send : State::receive;
            (sending ? senders : receivers).push(caller);
        }
        return peer;
    }
};
}
