// SyncRelease.cc - explicit sync release points of every committed buffer.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "SyncRelease.hh"

#include "Server.hh"
#include "Trace.hh"

#include <cinttypes>
#include <xf86drm.h>

namespace fbwl {

namespace {

constexpr uint32_t kHeldMs = 3000;     // a buffer held this long (not shown) is reported
constexpr uint32_t kCheckEveryMs = 2000;

ReleaseLedger::Ops timelineOps() {
    ReleaseLedger::Ops ops;
    ops.ref = [](void *tl) { wlr_drm_syncobj_timeline_ref(static_cast<wlr_drm_syncobj_timeline *>(tl)); };
    ops.unref = [](void *tl) { wlr_drm_syncobj_timeline_unref(static_cast<wlr_drm_syncobj_timeline *>(tl)); };
    ops.isSignalled = [](void *tl, uint64_t point) {
        bool signalled = false;
        if (!wlr_drm_syncobj_timeline_check(static_cast<wlr_drm_syncobj_timeline *>(tl), point,
                                            DRM_SYNCOBJ_WAIT_FLAGS_WAIT_FOR_SUBMIT, &signalled))
            return true; // cannot tell: leave it to its owner
        return signalled;
    };
    ops.signal = [](void *tl, uint64_t point) {
        auto *t = static_cast<wlr_drm_syncobj_timeline *>(tl);
        if (drmSyncobjTimelineSignal(t->drm_fd, &t->handle, &point, 1) != 0)
            wlr_log_errno(WLR_ERROR, "explicit sync: drmSyncobjTimelineSignal failed");
    };
    return ops;
}

} // namespace

SyncRelease::SyncRelease(Server &s) : m_server(s), m_ledger(timelineOps()) {}

SyncRelease::~SyncRelease() {
    m_watches.clear(); // their listeners are on buffers
    m_finished.clear();
    if (m_idle)
        wl_event_source_remove(m_idle);
    if (m_timer)
        wl_event_source_remove(m_timer);
}

void SyncRelease::commit(wlr_surface *surf) {
    if (!(surf->current.committed & WLR_SURFACE_STATE_BUFFER) || !surf->buffer || !surf->buffer->source)
        return;
    wlr_linux_drm_syncobj_surface_v1_state *st = wlr_linux_drm_syncobj_v1_get_surface_state(surf);
    if (!st || !st->release_timeline)
        return; // not an explicit sync client
    wlr_buffer *b = surf->buffer->source;
    FBWL_TRACE(Sync, "sync %s: commit buffer %p acquire %" PRIu64 " release %" PRIu64,
               m_server.describeSurface(surf).c_str(), static_cast<void *>(b), st->acquire_point, st->release_point);
    if (m_ledger.committed(b, surf, st->release_timeline, st->release_point, m_server.nowMsec())) {
        auto w = std::make_unique<Watch>();
        w->release.connect(&b->events.release, [this, b](void *) { bufferDone(b); });
        w->destroy.connect(&b->events.destroy, [this, b](void *) { bufferDone(b); });
        m_watches[b] = std::move(w);
    }
    if (!m_timer)
        m_timer = wl_event_loop_add_timer(m_server.loop, [](void *d) -> int {
            static_cast<SyncRelease *>(d)->checkHeld();
            return 0;
        }, this);
    wl_event_source_timer_update(m_timer, kCheckEveryMs);
}

void SyncRelease::surfaceGone(wlr_surface *surf) { m_ledger.surfaceGone(surf); }

void SyncRelease::bufferDone(wlr_buffer *b) {
    FBWL_TRACE(Sync, "sync: buffer %p released", static_cast<void *>(b));
    m_ledger.released(b);
    // off the buffer now: wlroots asserts that nothing listens to a
    // buffer's destroy any more once it is emitted. Deleted at idle, we
    // are in one of its listeners (Listener copies its function first).
    auto it = m_watches.find(b);
    if (it != m_watches.end()) {
        it->second->release.disconnect();
        it->second->destroy.disconnect();
        m_finished.push_back(std::move(it->second));
        m_watches.erase(it);
    }
    settleSoon();
}

// after this turn of the event loop: wlroots' scene signals the points of
// the buffers it showed in its own release handlers
void SyncRelease::settleSoon() {
    if (!m_idle)
        m_idle = wl_event_loop_add_idle(m_server.loop, [](void *d) {
            auto *self = static_cast<SyncRelease *>(d);
            self->m_idle = nullptr;
            self->settle();
        }, this);
}

void SyncRelease::settle() {
    m_finished.clear();
    for (const ReleaseLedger::Missed &m : m_ledger.settle())
        wlr_log(WLR_ERROR,
                "explicit sync: release point %" PRIu64 " of buffer %p of %s was not signalled when the buffer was "
                "released (wlroots did not: it was not shown); signalled it",
                m.point, m.buffer,
                m.surface ? m_server.describeSurface(static_cast<wlr_surface *>(m.surface)).c_str()
                          : "a destroyed surface");
}

void SyncRelease::checkHeld() {
    auto isCurrent = [](ReleaseLedger::Buffer b, ReleaseLedger::Surface s) {
        auto *surf = static_cast<wlr_surface *>(s);
        return surf && surf->buffer && surf->buffer->source == b; // shown: held by right
    };
    for (const ReleaseLedger::Held &h : m_ledger.heldLongerThan(kHeldMs, m_server.nowMsec(), isCurrent))
        wlr_log(WLR_ERROR,
                "explicit sync: buffer %p of %s not released for %u ms (not its current one: the program may wait "
                "for its release point)",
                h.buffer,
                h.surface ? m_server.describeSurface(static_cast<wlr_surface *>(h.surface)).c_str()
                          : "a destroyed surface",
                h.ms);
    if (m_ledger.tracksAny())
        wl_event_source_timer_update(m_timer, kCheckEveryMs);
}

} // namespace fbwl
