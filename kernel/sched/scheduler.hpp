#pragma once
#include "arch/x86_64/frame.hpp"
struct limine_framebuffer;
namespace sched {
void framebuffer(const limine_framebuffer& fb);
[[noreturn]] void start(bool testing, bool benchmark);
[[noreturn]] void services(bool testing);
void interrupt(InterruptFrame& frame, uint64_t fault_address);
}
