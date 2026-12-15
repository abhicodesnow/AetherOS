#include "pci.hpp"
#include "mm/frames.hpp"
#include "arch/x86_64/cpu.hpp"

namespace pci {
namespace {
uint32_t read32(uint16_t port) {
    uint32_t x;
    asm volatile("inl %1, %0" : "=a"(x) : "Nd"(port));
    return x;
}
void write32(uint16_t port, uint32_t value) {
    asm volatile("outl %0, %1" : : "a"(value), "Nd"(port));
}
uint32_t config(unsigned slot, unsigned offset) {
    write32(0xcf8, 0x80000000 | (slot << 11) | offset);
    return read32(0xcfc);
}
}

// QEMU q35 attaches both legacy VirtIO devices to bus zero. The kernel
// grants just BAR0 I/O, never the PCI configuration address/data ports.
Device discover(uint16_t device_id) {
    for (unsigned slot = 0; slot < 32; ++slot) {
        if (config(slot, 0) != (uint32_t(device_id) << 16 | 0x1af4)) continue;
        auto bar = config(slot, 0x10);
        if (!(bar & 1) || !(bar & 0xfffc)) continue;
        write32(0xcfc, 0xffffffff);
        uint16_t size = -(read32(0xcfc) & 0xfffc);
        write32(0xcfc, bar);
        if (size < 20 || size > 256) continue;
        auto command = config(slot, 4);
        write32(0xcfc, (command & 0xffff) | 5);
        auto dma = mm::dma_block(16);
        if (!dma) panic("DMA region unavailable");
        return {uint16_t(bar & 0xfffc), size, dma};
    }
    return {};
}

int64_t access(const Device& dev, bool write, uint64_t offset, uint64_t width, uint32_t value) {
    if (offset >= dev.size || width > dev.size - offset || (offset & (width - 1))) return -1;
    uint16_t port = dev.base + offset;
    if (write) {
        // BAR0 is a limited protocol surface. A queue must start within
        // the driver's reserved DMA range and have room for a split ring.
        if (offset == 8 && width == 4) {
            uint64_t start = uint64_t(value) << 12;
            if (start < dev.dma || start > dev.dma + 12 * mm::page) return -1;
        } else if (!((offset == 4 && width == 4) || (offset == 14 && width == 2) ||
                     (offset == 16 && width == 2) || (offset == 18 && width == 1))) return -1;
        if (width == 1) cpu::out8(port, value);
        else if (width == 2) asm volatile("outw %0, %1" : : "a"(uint16_t(value)), "Nd"(port));
        else write32(port, value);
        return 0;
    }
    if (width == 1) return cpu::in8(port);
    if (width == 2) {
        uint16_t result;
        asm volatile("inw %1, %0" : "=a"(result) : "Nd"(port));
        return result;
    }
    if (width == 4) return read32(port);
    return -1;
}
}
