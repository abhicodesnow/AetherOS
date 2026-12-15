#pragma once
#include "abi.hpp"

namespace abi {
// One producer, one compositor. The compositor maps the page set read-only.
// Each slot stores opaque XRGB pixels. Even sequence numbers commit a frame.
constexpr Handle surface = 14;
constexpr Word surface_va = 0x14000000;
constexpr unsigned surface_w = 320, surface_h = 160;
struct Surface {
    uint32_t sequence;
    uint32_t pixels[2][surface_h][surface_w];
};
constexpr unsigned surface_pages = (sizeof(Surface)+4095)/4096;
}
