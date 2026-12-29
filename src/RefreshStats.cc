// RefreshStats.cc - how evenly a monitor got its frames.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "RefreshStats.hh"

namespace fbwl {

void RefreshStats::committed(uint32_t seq, bool repeat) {
    m_commits[m_next] = {seq, repeat, true};
    m_next = (m_next + 1) % m_commits.size();
}

void RefreshStats::presented(uint32_t seq, int64_t whenNs, int64_t periodNs, bool counting) {
    ++m_presents;
    int64_t gap = m_lastNs < 0 ? 0 : whenNs - m_lastNs;
    m_lastNs = whenNs;
    // late: clearly more than one refresh (a fifth more: the timestamps
    // jitter a little)
    if (!counting || periodNs <= 0 || gap <= periodNs + periodNs / 5)
        return;
    bool repeat = false;
    for (const Commit &c : m_commits)
        if (c.used && c.seq == seq)
            repeat = c.repeat;
    ++(repeat ? m_lateRepeats : m_lateRendered);
    if (gap > m_maxGapNs)
        m_maxGapNs = gap;
}

} // namespace fbwl
