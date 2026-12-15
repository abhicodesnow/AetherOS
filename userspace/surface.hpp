#pragma once
#include "system.hpp"
#include <aether/surface.hpp>
namespace sys {
inline Surface* map_surface(bool writable) {
    for (Word i = 0; i < surface_pages; ++i)
        if (call(Call::map, surface, surface_va + i*4096, writable ? write : read, i))
            return nullptr;
    return reinterpret_cast<Surface*>(surface_va);
}
}
