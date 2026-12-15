#include "smp.hpp"
#include "cpu.hpp"

namespace {
using Byte = const uint8_t;
volatile uint32_t* lapic;
uint32_t timer_period;
uint64_t frequency;

template<typename T>
T read(Byte* address) {
    T value;
    __builtin_memcpy(&value, address, sizeof(T));
    return value;
}

bool checksum(Byte* bytes, uint32_t length) {
    uint8_t sum = 0;
    for (uint32_t i = 0; i < length; ++i) sum += bytes[i];
    return sum == 0;
}

// Limine base revision 2 provides a direct map of the first 4 GiB.
Byte* physical(uint64_t address, uint64_t hhdm, uint32_t size) {
    if (address < 4096 || address > (1ull << 32) - size)
        panic("unsupported ACPI or APIC address");
    return reinterpret_cast<Byte*>(hhdm + address);
}

constexpr unsigned header_size = 36;
uint32_t table_length(Byte* table, uint64_t hhdm) {
    auto size = read<uint32_t>(table + 4);
    if (size < header_size || size > 1024 * 1024) panic("invalid ACPI length");
    physical(reinterpret_cast<uint64_t>(table) - hhdm, hhdm, size);
    if (!checksum(table, size)) panic("invalid ACPI checksum");
    return size;
}

Byte* find_madt(Byte* rsdp, uint64_t hhdm) {
    if (__builtin_memcmp(rsdp, "RSD PTR ", 8) || !checksum(rsdp, 20))
        panic("invalid RSDP");
    bool extended = rsdp[15] >= 2;
    if (extended && (read<uint32_t>(rsdp + 20) != 36 || !checksum(rsdp, 36)))
        panic("invalid extended RSDP");
    uint64_t root_addr = extended ? read<uint64_t>(rsdp + 24) : 0;
    if (!root_addr) {
        extended = false;
        root_addr = read<uint32_t>(rsdp + 16);
    }
    Byte* root = physical(root_addr, hhdm, header_size);
    if (__builtin_memcmp(root, extended ? "XSDT" : "RSDT", 4)) panic("invalid ACPI root");
    auto size = table_length(root, hhdm);
    unsigned stride = extended ? 8 : 4;
    if ((size - header_size) % stride) panic("truncated ACPI root");
    for (unsigned i = header_size; i < size; i += stride) {
        uint64_t addr = extended ? read<uint64_t>(root + i) : read<uint32_t>(root + i);
        Byte* table = physical(addr, hhdm, header_size);
        if (!__builtin_memcmp(table, "APIC", 4)) return table;
    }
    panic("MADT missing");
}

volatile uint32_t* mmio(uint64_t address, uint64_t hhdm) {
    if (address & 0xfff) panic("unaligned APIC");
    physical(address, hhdm, 4096);
    return reinterpret_cast<volatile uint32_t*>(hhdm + address);
}

struct Controller {
    volatile uint32_t* io;
    uint32_t base;
    unsigned last;
};
Controller controllers[8];
struct Route {
    uint32_t gsi;
    uint32_t flags;
    volatile uint32_t* io;
    uint32_t reg;
    uint32_t value;
};
Route inputs[2] = {{1, 0, nullptr, 0, 0}, {12, 0, nullptr, 0, 0}};
unsigned pending;

void mask_ioapic(volatile uint32_t* io, uint32_t base, unsigned index) {
    io[0] = 1; // IOAPICVER through indirect register window
    unsigned last = (io[4] >> 16) & 0xff;
    if (index >= 8) panic("too many I/O APICs");
    controllers[index] = {io, base, last};
    if (last > 119) panic("invalid I/O APIC version");
    for (unsigned i = 0; i <= last; ++i) {
        io[0] = 0x10 + 2 * i;
        io[4] = 1u << 16; // keep masked until a driver owns the IRQ
        io[0] = 0x11 + 2 * i;
        io[4] = 0;
    }
}

uint64_t configure_madt(Byte* table, uint64_t hhdm) {
    auto size = table_length(table, hhdm);
    if (size < 44) panic("truncated MADT");
    uint64_t local = read<uint32_t>(table + 36);
    if (read<uint32_t>(table + 40) & 1) {
        cpu::out8(0x21, 0xff);
        cpu::out8(0xa1, 0xff);
    }
    unsigned controllers = 0;
    for (unsigned pos = 44; pos < size;) {
        Byte* entry = table + pos;
        if (size - pos < 2 || entry[1] < 2 || entry[1] > size - pos)
            panic("invalid MADT entry");
        if (entry[0] == 1) {
            if (entry[1] < 12) panic("truncated I/O APIC entry");
            mask_ioapic(mmio(read<uint32_t>(entry + 4), hhdm), read<uint32_t>(entry+8), controllers);
            ++controllers;
        } else if (entry[0] == 2) {
            if (entry[1] < 10) panic("truncated MADT IRQ override");
            if (entry[2] == 0 && (entry[3] == 1 || entry[3] == 12)) {
                auto& route = inputs[entry[3] == 12];
                route.gsi = read<uint32_t>(entry+4);
                unsigned flags = read<uint16_t>(entry+8);
                if ((flags & 3) == 3) route.flags |= 1u << 13;
                if ((flags & 12) == 12) route.flags |= 1u << 15;
            }
        } else if (entry[0] == 5) {
            if (entry[1] < 12) panic("truncated LAPIC override");
            local = read<uint64_t>(entry + 4);
        }
        pos += entry[1];
    }
    if (!controllers) panic("no I/O APIC");
    serial::write("[acpi] MADT ioapics=");
    serial::decimal(controllers);
    serial::write(" lapic=");
    serial::hex(local);
    serial::write("\n");
    return local;
}

constexpr unsigned timer_lvt = 0x320 / 4;
constexpr unsigned initial = 0x380 / 4;
constexpr unsigned current = 0x390 / 4;

// Measure the local timer against a 10 ms PIT channel 2 one-shot.
uint32_t calibrate() {
    constexpr uint16_t count = 11932;
    const uint8_t original = cpu::in8(0x61);
    cpu::out8(0x61, original & ~3);
    cpu::out8(0x43, 0xb0);
    cpu::out8(0x42, count & 0xff);
    cpu::out8(0x42, count >> 8);
    lapic[initial] = 0xffffffff;
    uint64_t start = cpu::cycles();
    cpu::out8(0x61, (original & ~2) | 1);
    for (unsigned i = 0; i < 10000000; ++i) {
        if (cpu::in8(0x61) & 0x20) {
            frequency = (cpu::cycles()-start) / 10;
            const auto elapsed = 0xffffffff - lapic[current];
            cpu::out8(0x61, original);
            if (!elapsed || elapsed == 0xffffffff) panic("invalid timer sample");
            return elapsed;
        }
    }
    panic("PIT timeout");
}
}

void cpu::start_timer(uint64_t rsdp, uint64_t hhdm) {
    const auto address = configure_madt(find_madt(reinterpret_cast<Byte*>(rsdp), hhdm), hhdm);
    uint32_t low, high;
    asm volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(0x1b));
    if (high || (low & 0xfffff000) != address || (low & 0xc00) != 0x800)
        panic("expected enabled xAPIC at MADT address");
    lapic = mmio(address, hhdm);
    lapic[0xf0 / 4] = 0x100 | spurious_vector;
    lapic[0x80 / 4] = 0;
    lapic[timer_lvt] = (1 << 16) | timer_vector;
    lapic[0x3e0 / 4] = 3; // divide by 16
    timer_period = calibrate() / 3; // 300 Hz, five interrupts per 60 Hz frame
    if (!frequency) panic("invalid TSC calibration");
    serial::write("[timer] tsc_per_ms=");
    serial::decimal(frequency);
    serial::write("\n");
    start_local_timer();
}

uint64_t cpu::cycles_per_ms() { return frequency; }

uint32_t cpu::apic_id() { return lapic ? lapic[0x20 / 4] >> 24 : 0; }

void cpu::start_local_timer() {
    lapic[0xf0 / 4] = 0x100 | spurious_vector;
    lapic[0x80 / 4] = 0;
    lapic[0x3e0 / 4] = 3;
    lapic[timer_lvt] = (1 << 17) | timer_vector;
    lapic[initial] = timer_period;
}

void cpu::timer_interrupt() {
    local_tick();
    lapic[0xb0 / 4] = 0; // EOI
}

uint64_t cpu::ticks() {
    return local_ticks(0) / 3;
}

// The input service and its interrupt lines are pinned to the bootstrap CPU.
// Access to the indirect I/O APIC window is serialized there with IF clear.
void cpu::enable_input() {
    for (unsigned i = 0; i < 2; ++i) {
        auto& r = inputs[i];
        for (auto& c : controllers) {
            if (!c.io || r.gsi < c.base || r.gsi - c.base > c.last) continue;
            r.io = c.io;
            r.reg = 0x10 + 2 * (r.gsi - c.base);
            r.value = r.flags | (input_vector + i);
            r.io[0] = r.reg + 1;
            r.io[4] = apic_id() << 24;
            r.io[0] = r.reg;
            r.io[4] = r.value;
            break;
        }
    }
}

bool cpu::input_interrupt(uint64_t vector) {
    if (vector < input_vector || vector > input_vector + 1) return false;
    unsigned i = vector - input_vector;
    auto& r = inputs[i];
    if (!r.io) return false;
    r.io[0] = r.reg;
    r.io[4] = r.value | (1u << 16);
    pending |= 1u << i;
    lapic[0xb0 / 4] = 0;
    return true;
}

unsigned cpu::acknowledge_input() {
    unsigned mask = pending;
    pending = 0;
    for (unsigned i = 0; i < 2; ++i) {
        if (!(mask & (1u << i))) continue;
        auto& r = inputs[i];
        r.io[0] = r.reg;
        r.io[4] = r.value;
    }
    return mask;
}
