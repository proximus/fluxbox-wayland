// SyncRelease.hh - explicit sync release points of every committed buffer
// (see ReleaseLedger.hh): fed from all surface commits, settled when the
// buffers are released.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "Listener.hh"
#include "ReleaseLedger.hh"

#include <map>
#include <memory>
#include <vector>

struct wl_event_source;
struct wlr_buffer;
struct wlr_surface;

namespace fbwl {

class Server;

class SyncRelease {
public:
    explicit SyncRelease(Server &s);
    ~SyncRelease();
    SyncRelease(const SyncRelease &) = delete;
    SyncRelease &operator=(const SyncRelease &) = delete;

    void commit(wlr_surface *surf); // after every surface commit
    void surfaceGone(wlr_surface *surf);

private:
    struct Watch {
        Listener release, destroy;
    };
    void bufferDone(wlr_buffer *b);
    void settleSoon();
    void settle();
    void checkHeld();

    Server &m_server;
    ReleaseLedger m_ledger;
    std::map<wlr_buffer *, std::unique_ptr<Watch>> m_watches;
    std::vector<std::unique_ptr<Watch>> m_finished; // off their buffer, deleted at idle
    wl_event_source *m_idle = nullptr;
    wl_event_source *m_timer = nullptr;
};

} // namespace fbwl
