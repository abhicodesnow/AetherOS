#pragma once
#include "system.hpp"
#include <aether/session.hpp>

namespace sys {
inline Session& bus() { return *reinterpret_cast<Session*>(session_va); }
inline bool connect() {
    for (Word i = 0; i < session_pages; ++i)
        if (call(Call::map, session, session_va + i * 4096, write, i)) return false;
    return true;
}
inline void sleep(unsigned ticks = 1) { call(Call::sleep, 0, ticks); }
inline Word now() { return call(Call::ticks); }
inline bool metrics(Metrics& out) { return !call(Call::metrics, telemetry, Word(&out)); }
}
