// HeldBuffers.hh - explicit sync (linux-drm-syncobj-v1): the buffers its
// programs committed that the compositor still holds. A program waits for
// a buffer's release point before it reuses the buffer (NVIDIA's EGL
// does); wlroots signals it (0.20: each commit's, once nothing holds the
// buffer any more). One held long that its surface does not show any more
// is a buffer the program may wait for in vain: this tells which.
//
// The bookkeeping only: buffers and surfaces are opaque (SyncBuffers.cc
// has the wlroots side).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <vector>

namespace fbwl {

class HeldBuffers {
public:
    using Buffer = const void *;
    using Surface = void *;

    // a buffer held longer than asked, not the one its surface shows
    struct Held {
        Buffer buffer;
        Surface surface; // nullptr once destroyed
        uint32_t ms;
    };

    // surface s committed buffer b; true when b is new here (the caller
    // watches its release)
    bool committed(Buffer b, Surface s, uint32_t nowMs);
    // the compositor is done with b (released, or destroyed)
    void released(Buffer b);
    void surfaceGone(Surface s);
    bool tracks(Buffer b) const { return m_buffers.count(b) != 0; }
    bool tracksAny() const { return !m_buffers.empty(); }

    // Buffers held at least ms since they were committed last, except
    // their surface's current one (held by right); each reported once
    // (until committed again).
    std::vector<Held> heldLongerThan(uint32_t ms, uint32_t nowMs, const std::function<bool(Buffer, Surface)> &isCurrent);

private:
    struct Record {
        Surface surface = nullptr;
        uint32_t since = 0; // committed last
        bool reported = false;
    };
    std::map<Buffer, Record> m_buffers;
};

} // namespace fbwl
