#include <limine.h>
#include "cpu.hpp"
#include "smp.hpp"
#include "mm/space.hpp"

namespace cpu {
namespace {
struct alignas(64) Local {
    uint64_t kernel_stack;
    uint64_t user_stack;
    uint64_t interrupts;
    unsigned logical_id;
    bool online;
};
Local cores[max_cores];
static_assert(__builtin_offsetof(Local, logical_id) == 24);
unsigned total = 1;
using Entry = void (*)();
Entry work;
extern "C" void syscall_gate();

void wrmsr(uint32_t msr, uint64_t value) {
    asm volatile("wrmsr" : : "c"(msr), "a"(uint32_t(value)), "d"(uint32_t(value >> 32)) : "memory");
}

[[noreturn]] void secondary(limine_mp_info* info) {
    asm volatile("cli; cld");
    unsigned id = info->extra_argument;
    mm::protect_cpu();
    mm::kernel_space.activate();
    install_tables(id);
    start_local_timer();
    __atomic_store_n(&cores[id].online, true, __ATOMIC_RELEASE);
    for (;;) {
        auto entry = __atomic_load_n(&work, __ATOMIC_ACQUIRE);
        if (entry) entry();
        asm volatile("sti; hlt; cli" : : : "memory");
    }
}
}

void install_syscalls(unsigned id, uint64_t stack) {
    uint64_t cr0, cr4;
    asm volatile("mov %%cr0, %0" : "=r"(cr0));
    asm volatile("mov %%cr4, %0" : "=r"(cr4));
    asm volatile("mov %0, %%cr0" : : "r"((cr0 & ~12ull) | 2) : "memory");
    // Userspace targets SSE2. Keep AVX disabled until XSAVE is supported.
    asm volatile("mov %0, %%cr4" : : "r"((cr4 | 0x600) & ~(1ull << 18)) : "memory");
    cores[id].kernel_stack = stack;
    cores[id].logical_id = id;
    wrmsr(0xc0000102, uint64_t(&cores[id])); // IA32_KERNEL_GS_BASE
    // Preserve RPL 3 even on CPUs that derive SYSRET's SS directly from STAR.
    // The resulting SS=0x1b and CS=0x23 must survive a later IRQ and IRETQ.
    wrmsr(0xc0000081, (0x13ull << 48) | (0x08ull << 32));
    wrmsr(0xc0000082, uint64_t(syscall_gate));
    wrmsr(0xc0000084, 0x47700); // mask AC, NT, TF, IF and DF
    uint32_t lo, hi;
    asm volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(0xc0000080));
    wrmsr(0xc0000080, (uint64_t(hi) << 32) | lo | 1); // EFER.SCE
}

unsigned count() { return total; }
unsigned index() {
    // Interrupt gates and scheduler entry mask IRQs. Read our per-CPU slot
    // without an emulated APIC MMIO operation on every system call.
    unsigned id;
    asm volatile("swapgs; movl %%gs:24, %0; swapgs" : "=r"(id) : : "memory");
    return id;
}
void local_tick() { __atomic_fetch_add(&cores[index()].interrupts, 1, __ATOMIC_RELAXED); }
uint64_t local_ticks(unsigned id) {
    return __atomic_load_n(&cores[id].interrupts, __ATOMIC_RELAXED);
}
void release_cores(Entry entry) { __atomic_store_n(&work, entry, __ATOMIC_RELEASE); }

void start_cores(limine_mp_response* topology) {
    if (topology) {
        for (unsigned i = 0; i < topology->cpu_count && total < max_cores; ++i) {
            auto* ap = topology->cpus[i];
            if (ap->lapic_id == topology->bsp_lapic_id || ap->lapic_id >= 256) continue;
            unsigned id = total++;
            ap->extra_argument = id;
            __atomic_store_n(&ap->goto_address, secondary, __ATOMIC_RELEASE);
        }
    }
    auto start = ticks();
    for (unsigned id = 1; id < total; ++id) {
        while (!__atomic_load_n(&cores[id].online, __ATOMIC_ACQUIRE) || !local_ticks(id)) {
            if (ticks() - start > 200) panic("secondary CPU failed timer check");
            asm volatile("hlt");
        }
    }
    serial::write("[smp] CPUs online=");
    serial::decimal(total);
    serial::write("\n");
}
}
