#pragma once
#include "arch/x86_64/frame.hpp"
#include "cap/space.hpp"
#include "mm/space.hpp"

namespace sched {
enum class State { empty, ready, running, send, receive, dead };
struct Task {
    InterruptFrame registers{};
    mm::Space memory{};
    cap::Space caps{};
    mm::Space snapshot{};
    InterruptFrame saved{};
    cap::Token attached{};
    State state = State::empty;
    Task* next = nullptr;
    unsigned priority = 0;
    abi::Role role{};
};

// Intrusive FIFO. A task is on exactly one ready or endpoint queue, or running.
struct Queue {
    Task* head = nullptr;
    Task* tail = nullptr;
    void push(Task& task) {
        task.next = nullptr;
        if (tail) tail->next = &task;
        else head = &task;
        tail = &task;
    }
    Task* pop() {
        Task* item = head;
        if (item) {
            head = item->next;
            if (!head) tail = nullptr;
            item->next = nullptr;
        }
        return item;
    }
};
}
