#pragma once
#include <stdint.h>
struct limine_mp_response;
namespace cpu {
constexpr unsigned max_cores = 8;
void start_cores(limine_mp_response* topology);
unsigned count();
unsigned index();
void start_local_timer();
uint32_t apic_id();
void local_tick();
uint64_t local_ticks(unsigned index);
void release_cores(void (*entry)());
void install_syscalls(unsigned id, uint64_t stack);
}
