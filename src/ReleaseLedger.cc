// ReleaseLedger.cc - the account of explicit sync release points.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "ReleaseLedger.hh"

namespace fbwl {

ReleaseLedger::~ReleaseLedger() {
    for (auto &[b, r] : m_buffers)
        for (Point &p : r.points)
            m_ops.unref(p.timeline);
    for (Settling &s : m_settle)
        m_ops.unref(s.point.timeline);
}

bool ReleaseLedger::committed(Buffer b, Surface s, Timeline tl, uint64_t point, uint32_t nowMs) {
    auto [it, fresh] = m_buffers.try_emplace(b);
    Record &r = it->second;
    r.surface = s;
    r.since = nowMs;
    r.reported = false;
    m_ops.ref(tl);
    r.points.push_back({tl, point});
    return fresh;
}

void ReleaseLedger::released(Buffer b) {
    auto it = m_buffers.find(b);
    if (it == m_buffers.end())
        return;
    for (Point &p : it->second.points)
        m_settle.push_back({b, it->second.surface, p});
    m_buffers.erase(it);
}

void ReleaseLedger::surfaceGone(Surface s) {
    for (auto &[b, r] : m_buffers)
        if (r.surface == s)
            r.surface = nullptr;
    for (Settling &st : m_settle)
        if (st.surface == s)
            st.surface = nullptr;
}

std::vector<ReleaseLedger::Missed> ReleaseLedger::settle() {
    std::vector<Missed> missed;
    std::vector<Settling> todo;
    todo.swap(m_settle);
    for (Settling &s : todo) {
        if (!m_ops.isSignalled(s.point.timeline, s.point.point)) {
            m_ops.signal(s.point.timeline, s.point.point);
            missed.push_back({s.buffer, s.surface, s.point.point});
        }
        m_ops.unref(s.point.timeline);
    }
    return missed;
}

std::vector<ReleaseLedger::Held> ReleaseLedger::heldLongerThan(uint32_t ms, uint32_t nowMs,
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
