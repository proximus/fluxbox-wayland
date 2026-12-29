// RefreshStats.cc - how evenly a monitor got its frames.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "RefreshStats.hh"

namespace fbwl {

void RefreshStats::committed(uint32_t seq, bool repeat, int64_t frameEventNs, int64_t commitNs) {
    m_commits[m_next] = {seq, repeat, true, frameEventNs, commitNs};
    m_next = (m_next + 1) % m_commits.size();
}

std::optional<RefreshStats::Late> RefreshStats::presented(uint32_t seq, int64_t whenNs, int64_t periodNs,
                                                          bool counting) {
    ++m_presents;
    int64_t before = m_lastNs;
    int64_t gap = before < 0 ? 0 : whenNs - before;
    m_lastNs = whenNs;
    // late: clearly more than one refresh (a fifth more: the timestamps
    // jitter a little)
    int64_t limit = periodNs + periodNs / 5;
    if (!counting || periodNs <= 0 || gap <= limit)
        return std::nullopt;
    Late l;
    l.gapNs = gap;
    for (const Commit &c : m_commits)
        if (c.used && c.seq == seq) {
            l.repeat = c.repeat;
            l.frameEventAfterNs = c.frameEventNs - before;
            l.commitAfterNs = c.commitNs - before;
            // a commit later than a refresh after the one before cannot make
            // the next refresh: who made it late
            if (l.frameEventAfterNs > periodNs)
                l.cause = Cause::LoopBusy;
            else if (l.commitAfterNs > periodNs)
                l.cause = Cause::SlowCommit;
            else
                l.cause = Cause::LateFlip;
        }
    ++(l.repeat ? m_lateRepeats : m_lateRendered);
    if (gap > m_maxGapNs)
        m_maxGapNs = gap;
    return l;
}

const char *RefreshStats::causeText(Cause c) {
    switch (c) {
    case Cause::LoopBusy: return "the frame event came late (the main loop was busy)";
    case Cause::SlowCommit: return "committing took long";
    case Cause::LateFlip: return "committed in time, the page flip came late";
    default: return "its commit is not known";
    }
}

} // namespace fbwl
