#pragma once
#include "arch/x86_64/frame.hpp"
namespace sched {
[[noreturn]] void start(bool testing, bool benchmark);
void interrupt(InterruptFrame& frame, uint64_t fault_address);
}
