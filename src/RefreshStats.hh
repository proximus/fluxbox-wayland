// RefreshStats.hh - how evenly a monitor got its frames: the time between
// two refreshes (wlroots' present events), and the late ones counted
// apart for the frames rendered and the shown frame repeated (adaptive
// sync holding the desktop at the highest rate: a late one is a slower
// refresh, which an OLED shows as a flicker). _outputs: presents, late,
// maxgap; FBWL_TRACE=frame: each late one and why.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace fbwl {

class RefreshStats {
public:
    // why a refresh came late, from the times of its frame
    enum class Cause {
        Unknown,   // its commit was not noted
        LoopBusy,  // the frame event came late: the main loop did something else
        SlowCommit, // the frame event in time, the commit late: our work in the frame
        LateFlip,  // committed in time: the page flip came late (the GPU, the driver)
    };
    struct Late {
        int64_t gapNs = 0;
        bool repeat = false;
        Cause cause = Cause::Unknown;
        int64_t frameEventAfterNs = 0, commitAfterNs = 0; // after the refresh before
    };

    // a frame committed: its commit_seq, whether it was the shown one
    // again, when its frame event came and when it was committed (ns,
    // monotonic)
    void committed(uint32_t seq, bool repeat, int64_t frameEventNs, int64_t commitNs);
    // a present event: its commit_seq, when (ns, monotonic) and the
    // monitor's refresh period (ns); `counting`: a gap counts as late (held
    // steady; otherwise long gaps are the monitor waiting for something
    // new). A late one is returned.
    std::optional<Late> presented(uint32_t seq, int64_t whenNs, int64_t periodNs, bool counting);

    uint64_t presents() const { return m_presents; }
    uint64_t lateRendered() const { return m_lateRendered; }
    uint64_t lateRepeats() const { return m_lateRepeats; }
    int64_t maxGapNs() const { return m_maxGapNs; } // the longest counted one

    static const char *causeText(Cause c);

private:
    struct Commit {
        uint32_t seq = 0;
        bool repeat = false;
        bool used = false;
        int64_t frameEventNs = 0, commitNs = 0;
    };
    std::array<Commit, 16> m_commits{}; // the last ones, for their kind and times
    std::size_t m_next = 0;
    int64_t m_lastNs = -1;
    uint64_t m_presents = 0, m_lateRendered = 0, m_lateRepeats = 0;
    int64_t m_maxGapNs = 0;
};

} // namespace fbwl
