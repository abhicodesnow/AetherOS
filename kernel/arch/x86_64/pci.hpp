#pragma once
#include <stdint.h>

namespace pci {
struct Device {
    uint16_t base, size;
    uint64_t dma;
};
Device discover(uint16_t device_id);
int64_t access(const Device& device, bool write, uint64_t offset, uint64_t width, uint32_t value);
}
