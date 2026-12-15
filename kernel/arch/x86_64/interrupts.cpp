#include "cpu.hpp"
#include "mm/space.hpp"

namespace {
struct [[gnu::packed]] Descriptor {
    uint16_t limit;
    uint64_t base;
};

struct [[gnu::packed]] Tss {
    uint32_t reserved;
    uint64_t rsp[3], reserved2, ist[7], reserved3;
    uint16_t reserved4, io_bitmap;
};
static_assert(sizeof(Tss) == 104);

struct [[gnu::packed]] Gate {
    uint16_t low, selector;
    uint8_t ist, attributes;
    uint16_t middle;
    uint32_t high, reserved;
};
static_assert(sizeof(Gate) == 16);

struct InterruptFrame {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rbp, rdi, rsi, rdx, rcx, rbx, rax;
    uint64_t vector, error, rip, cs, flags, rsp, ss;
};

extern "C" {
extern char stack_base[], stack_top[];
extern const uint64_t isr_table[256];
void load_tables(const Descriptor*, const Descriptor*);
}

alignas(16) uint64_t gdt[] = {
    0, 0x00af9a000000ffff, 0x00cf92000000ffff, // kernel code, data
    0x00cff2000000ffff, 0x00affa000000ffff,    // user data, code
    0, 0 // 64-bit TSS
};
alignas(16) Tss tss;
alignas(16) char fault_stack[16384];
alignas(16) Gate idt[256];

void field(const char* label, uint64_t value) {
    serial::write(label);
    serial::hex(value);
}

void trace(const InterruptFrame& frame) {
    field("\n[frame] ", frame.rip);
    uint64_t fp = frame.rbp;
    // Panic only walks the known bootstrap stack. Never follow arbitrary fault data.
    for (unsigned i = 0; i < 32; ++i) {
        if ((fp & 7) || fp < reinterpret_cast<uint64_t>(stack_base) ||
            fp > reinterpret_cast<uint64_t>(stack_top) - 16) break;
        auto* record = reinterpret_cast<const uint64_t*>(fp);
        if (!record[1]) break;
        field("\n[frame] ", record[1] - 1); // address inside the call instruction
        if (record[0] <= fp) break;
        fp = record[0];
    }
    serial::write("\n");
}
}

void cpu::install_tables() {
    tss.rsp[0] = reinterpret_cast<uint64_t>(stack_top);
    tss.ist[0] = reinterpret_cast<uint64_t>(fault_stack + sizeof(fault_stack));
    tss.io_bitmap = sizeof(Tss);
    const auto base = reinterpret_cast<uint64_t>(&tss);
    gdt[5] = (sizeof(Tss) - 1) | ((base & 0xffffff) << 16) |
             (0x89ull << 40) | (((base >> 24) & 0xff) << 56);
    gdt[6] = base >> 32;
    for (unsigned i = 0; i < 256; ++i) {
        const auto addr = isr_table[i];
        idt[i] = {uint16_t(addr), 0x08, uint8_t(i == 8), 0x8e,
                  uint16_t(addr >> 16), uint32_t(addr >> 32), 0};
    }
    const Descriptor gdtr{sizeof(gdt) - 1, reinterpret_cast<uint64_t>(gdt)};
    const Descriptor idtr{sizeof(idt) - 1, reinterpret_cast<uint64_t>(idt)};
    load_tables(&gdtr, &idtr);
}

void cpu::inject_double_fault() {
    // A non-present #GP gate causes a second exception during #GP delivery.
    // The CPU must switch to IST1 and enter vector 8.
    idt[13].attributes = 0x0e;
    asm volatile("mov %%ax, %%ds" : : "a"(0x38) : "memory");
}

extern "C" void handle_interrupt(const InterruptFrame* f) {
    if (f->vector == cpu::spurious_vector) return;
    if (f->vector == cpu::timer_vector) {
        cpu::timer_interrupt();
        return;
    }

    uint64_t cr2;
    asm volatile("mov %%cr2, %0" : "=r"(cr2));
    if (f->vector == 14 && mm::handle_write_fault(cr2, f->error)) return;
    if (f->vector == 8) {
        const auto address = reinterpret_cast<uint64_t>(f);
        const auto start = reinterpret_cast<uint64_t>(fault_stack);
        if (address >= start && address <= start + sizeof(fault_stack) - sizeof(*f))
            serial::write("[cpu] IST1 active\n");
    }
    serial::write("[fault] vector=");
    serial::decimal(f->vector);
    switch (f->vector) {
        case 0: serial::write(" #DE Divide error"); break;
        case 8: serial::write(" #DF Double fault"); break;
        case 13: serial::write(" #GP General protection"); break;
        case 14: serial::write(" #PF Page fault"); break;
        default: serial::write(" Unexpected interrupt"); break;
    }
    field(" error=", f->error);
    if (f->vector == 14) field(" cr2=", cr2);
    field("\nrip=", f->rip); field(" cs=", f->cs); field(" flags=", f->flags);
    field("\nrsp=", f->rsp); field(" ss=", f->ss); field(" rbp=", f->rbp);
    field("\nrax=", f->rax); field(" rbx=", f->rbx); field(" rcx=", f->rcx);
    field("\nrdx=", f->rdx); field(" rsi=", f->rsi); field(" rdi=", f->rdi);
    field("\nr8=", f->r8); field(" r9=", f->r9); field(" r10=", f->r10);
    field("\nr11=", f->r11); field(" r12=", f->r12); field(" r13=", f->r13);
    field("\nr14=", f->r14); field(" r15=", f->r15);
    trace(*f);
    panic("unhandled interrupt");
}
