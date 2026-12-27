// ReleaseLedger.hh - explicit sync (linux-drm-syncobj-v1): every buffer a
// client commits with a release point must get that point signalled once
// the compositor is done with the buffer, or the client may wait for it
// forever (NVIDIA's EGL does, before it reuses a buffer). wlroots 0.19
// signals it only for commits its scene shows; this keeps the account of
// every commit, independent of how (or whether) it is shown.
//
// The bookkeeping only: buffers, surfaces and timelines are opaque, the
// timeline operations are given (SyncRelease.cc has the wlroots side).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <vector>

namespace fbwl {

class ReleaseLedger {
public:
    using Buffer = const void *;
    using Surface = void *;
    using Timeline = void *;

    struct Ops {
        std::function<void(Timeline)> ref, unref;
        std::function<bool(Timeline, uint64_t)> isSignalled;
        std::function<void(Timeline, uint64_t)> signal;
    };
    // a release point nobody had signalled when its buffer was released:
    // signalled by settle()
    struct Missed {
        Buffer buffer;
        Surface surface; // nullptr once destroyed
        uint64_t point;
    };
    // a buffer held longer than asked, not the one its surface shows
    struct Held {
        Buffer buffer;
        Surface surface;
        uint32_t ms;
    };

    explicit ReleaseLedger(Ops ops) : m_ops(std::move(ops)) {}
    ~ReleaseLedger();
    ReleaseLedger(const ReleaseLedger &) = delete;
    ReleaseLedger &operator=(const ReleaseLedger &) = delete;

    // surface committed buffer b with release point (tl, point); returns
    // true when b is new to the ledger (the caller watches its release)
    bool committed(Buffer b, Surface s, Timeline tl, uint64_t point, uint32_t nowMs);
    // the compositor is done with b (released, or destroyed): its points
    // wait for settle()
    void released(Buffer b);
    void surfaceGone(Surface s);
    bool tracks(Buffer b) const { return m_buffers.count(b) != 0; }
    bool tracksAny() const { return !m_buffers.empty(); }
    bool settlePending() const { return !m_settle.empty(); }

    // Call when the release handlers have all run (on the next turn of the
    // event loop): signals the released buffers' points nobody signalled.
    std::vector<Missed> settle();
    // Buffers held at least ms, except their surface's current one (held
    // by right); each reported once (until committed again).
    std::vector<Held> heldLongerThan(uint32_t ms, uint32_t nowMs, const std::function<bool(Buffer, Surface)> &isCurrent);

private:
    struct Point {
        Timeline timeline;
        uint64_t point;
    };
    struct Record {
        Surface surface = nullptr;
        uint32_t since = 0; // committed last
        bool reported = false;
        std::vector<Point> points; // every commit of it since its last release
    };
    struct Settling {
        Buffer buffer;
        Surface surface;
        Point point;
    };
    Ops m_ops;
    std::map<Buffer, Record> m_buffers;
    std::vector<Settling> m_settle;
};

} // namespace fbwl
