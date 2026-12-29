// RefreshStats.hh - how evenly a monitor got its frames: the time between
// two refreshes (wlroots' present events), and the late ones counted
// apart for the frames rendered and the shown frame repeated (adaptive
// sync holding the desktop at the highest rate: a late one is a slower
// refresh, which an OLED shows as a flicker). _outputs: presents, late,
// maxgap.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace fbwl {

class RefreshStats {
public:
    // a frame committed: its commit_seq, and whether it was the shown one again
    void committed(uint32_t seq, bool repeat);
    // a present event: its commit_seq, when (ns, monotonic) and the
    // monitor's refresh period (ns); `counting`: a gap counts as late (held
    // steady; otherwise long gaps are the monitor waiting for something new)
    void presented(uint32_t seq, int64_t whenNs, int64_t periodNs, bool counting);

    uint64_t presents() const { return m_presents; }
    uint64_t lateRendered() const { return m_lateRendered; }
    uint64_t lateRepeats() const { return m_lateRepeats; }
    int64_t maxGapNs() const { return m_maxGapNs; } // the longest counted one

private:
    struct Commit {
        uint32_t seq = 0;
        bool repeat = false;
        bool used = false;
    };
    std::array<Commit, 16> m_commits{}; // the last ones, for their kind
    std::size_t m_next = 0;
    int64_t m_lastNs = -1;
    uint64_t m_presents = 0, m_lateRendered = 0, m_lateRepeats = 0;
    int64_t m_maxGapNs = 0;
};

} // namespace fbwl
