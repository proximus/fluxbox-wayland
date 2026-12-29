// PulseLoop.hh - libpulse's main loop interface (pa_mainloop_api) on the
// compositor's Wayland event loop, so the sound server's messages are
// handled in the main loop like any other input: no thread, no process.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <pulse/mainloop-api.h>

#include <list>
#include <memory>

struct wl_event_loop;
struct wl_event_source;

namespace fbwl {

class PulseLoop {
public:
    explicit PulseLoop(wl_event_loop *loop);
    ~PulseLoop(); // after the context that used it is gone
    PulseLoop(const PulseLoop &) = delete;
    PulseLoop &operator=(const PulseLoop &) = delete;

    pa_mainloop_api *api() { return &m_api; }

    // the implementation's (pa_io_event etc. are opaque to libpulse users)
    struct Io;
    struct Time;
    struct Defer;

private:
    static PulseLoop *self(const pa_mainloop_api *a) { return static_cast<PulseLoop *>(a->userdata); }
    void wakeDefers(); // the enabled defer events: in the next loop pass
    static int onDefers(int fd, uint32_t mask, void *data);
    void runDefers();
    void reap(); // events freed meanwhile

    wl_event_loop *m_loop;
    pa_mainloop_api m_api{};
    std::list<std::unique_ptr<Defer>> m_defers;
    int m_deferFd = -1;
    wl_event_source *m_deferSource = nullptr;
    bool m_deferWoken = false, m_runningDefers = false;
};

} // namespace fbwl
