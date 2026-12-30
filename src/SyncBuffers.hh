// SyncBuffers.hh - the buffers of explicit sync programs (see
// HeldBuffers.hh): fed from all surface commits, traced (FBWL_TRACE=sync),
// one held long and not shown reported.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "HeldBuffers.hh"
#include "Listener.hh"

#include <map>
#include <memory>
#include <vector>

struct wl_event_source;
struct wlr_buffer;
struct wlr_surface;

namespace fbwl {

class Server;

class SyncBuffers {
public:
    explicit SyncBuffers(Server &s);
    ~SyncBuffers();
    SyncBuffers(const SyncBuffers &) = delete;
    SyncBuffers &operator=(const SyncBuffers &) = delete;

    void commit(wlr_surface *surf); // after every surface commit
    void surfaceGone(wlr_surface *surf);

private:
    struct Watch {
        Listener release, destroy;
    };
    void bufferDone(wlr_buffer *b);
    void checkHeld();

    Server &m_server;
    HeldBuffers m_held;
    std::map<wlr_buffer *, std::unique_ptr<Watch>> m_watches;
    std::vector<std::unique_ptr<Watch>> m_finished; // off their buffer, deleted at idle
    wl_event_source *m_idle = nullptr;
    wl_event_source *m_timer = nullptr;
};

} // namespace fbwl
