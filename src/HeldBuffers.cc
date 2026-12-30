// HeldBuffers.cc - the buffers of explicit sync programs the compositor holds.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "HeldBuffers.hh"

namespace fbwl {

bool HeldBuffers::committed(Buffer b, Surface s, uint32_t nowMs) {
    auto [it, fresh] = m_buffers.try_emplace(b);
    Record &r = it->second;
    r.surface = s;
    r.since = nowMs;
    r.reported = false;
    return fresh;
}

void HeldBuffers::released(Buffer b) { m_buffers.erase(b); }

void HeldBuffers::surfaceGone(Surface s) {
    for (auto &[b, r] : m_buffers)
        if (r.surface == s)
            r.surface = nullptr;
}

std::vector<HeldBuffers::Held> HeldBuffers::heldLongerThan(uint32_t ms, uint32_t nowMs,
                                                           const std::function<bool(Buffer, Surface)> &isCurrent) {
    std::vector<Held> held;
    for (auto &[b, r] : m_buffers) {
        uint32_t age = nowMs - r.since;
        if (r.reported || age < ms || isCurrent(b, r.surface))
            continue;
        r.reported = true;
        held.push_back({b, r.surface, age});
    }
    return held;
}

} // namespace fbwl
