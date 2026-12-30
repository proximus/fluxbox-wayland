// SyncBuffers.cc - the buffers of explicit sync programs, on the wlroots side.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "SyncBuffers.hh"

#include "Server.hh"
#include "Trace.hh"

#include <cinttypes>

namespace fbwl {

namespace {
constexpr uint32_t kHeldMs = 3000; // a buffer held this long (not shown) is reported
constexpr uint32_t kCheckEveryMs = 2000;
} // namespace

SyncBuffers::SyncBuffers(Server &s) : m_server(s) {}

SyncBuffers::~SyncBuffers() {
    m_watches.clear(); // their listeners are on buffers
    m_finished.clear();
    if (m_idle)
        wl_event_source_remove(m_idle);
    if (m_timer)
        wl_event_source_remove(m_timer);
}

void SyncBuffers::commit(wlr_surface *surf) {
    if (!(surf->current.committed & WLR_SURFACE_STATE_BUFFER) || !surf->buffer || !surf->buffer->source)
        return;
    // a buffer with an acquire point has a release point too (the
    // protocol has both or none)
    wlr_linux_drm_syncobj_surface_v1_state *st = wlr_linux_drm_syncobj_v1_get_surface_state(surf);
    if (!st || !st->acquire_timeline)
        return; // not an explicit sync commit
    wlr_buffer *b = surf->buffer->source;
    FBWL_TRACE(Sync, "sync %s: commit buffer %p acquire %" PRIu64, m_server.describeSurface(surf).c_str(),
               static_cast<void *>(b), st->acquire_point);
    if (m_held.committed(b, surf, m_server.nowMsec())) {
        auto w = std::make_unique<Watch>();
        w->release.connect(&b->events.release, [this, b](void *) { bufferDone(b); });
        w->destroy.connect(&b->events.destroy, [this, b](void *) { bufferDone(b); });
        m_watches[b] = std::move(w);
    }
    if (!m_timer)
        m_timer = wl_event_loop_add_timer(m_server.loop, [](void *d) -> int {
            static_cast<SyncBuffers *>(d)->checkHeld();
            return 0;
        }, this);
    wl_event_source_timer_update(m_timer, kCheckEveryMs);
}

void SyncBuffers::surfaceGone(wlr_surface *surf) { m_held.surfaceGone(surf); }

void SyncBuffers::bufferDone(wlr_buffer *b) {
    FBWL_TRACE(Sync, "sync: buffer %p released", static_cast<void *>(b));
    m_held.released(b);
    // off the buffer now: wlroots asserts that nothing listens to a
    // buffer's destroy any more once it is emitted. Deleted at idle, we
    // are in one of its listeners (Listener copies its function first).
    auto it = m_watches.find(b);
    if (it == m_watches.end())
        return;
    it->second->release.disconnect();
    it->second->destroy.disconnect();
    m_finished.push_back(std::move(it->second));
    m_watches.erase(it);
    if (!m_idle)
        m_idle = wl_event_loop_add_idle(m_server.loop, [](void *d) {
            auto *self = static_cast<SyncBuffers *>(d);
            self->m_idle = nullptr;
            self->m_finished.clear();
        }, this);
}

void SyncBuffers::checkHeld() {
    auto isCurrent = [](HeldBuffers::Buffer b, HeldBuffers::Surface s) {
        auto *surf = static_cast<wlr_surface *>(s);
        return surf && surf->buffer && surf->buffer->source == b; // shown: held by right
    };
    for (const HeldBuffers::Held &h : m_held.heldLongerThan(kHeldMs, m_server.nowMsec(), isCurrent))
        wlr_log(WLR_ERROR,
                "explicit sync: buffer %p of %s not released for %u ms (not its current one: the program may wait "
                "for its release point)",
                h.buffer,
                h.surface ? m_server.describeSurface(static_cast<wlr_surface *>(h.surface)).c_str()
                          : "a destroyed surface",
                h.ms);
    if (m_held.tracksAny())
        wl_event_source_timer_update(m_timer, kCheckEveryMs);
}

} // namespace fbwl
