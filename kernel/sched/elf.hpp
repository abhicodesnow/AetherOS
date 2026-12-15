#pragma once
#include "mm/space.hpp"
#include "arch/x86_64/frame.hpp"

namespace sched {
bool load_program(mm::Space& space, InterruptFrame& initial, bool compositor);
}
