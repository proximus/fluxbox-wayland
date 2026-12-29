// PulseLoop.cc - libpulse's main loop interface on the Wayland event loop.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "PulseLoop.hh"

#include <wayland-server-core.h>

#include <sys/eventfd.h>
#include <sys/time.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <ctime>

// what libpulse's own main loops mean by it: a time event's timeval on
// the monotonic clock, marked in tv_usec (pulsecore/core-rtclock.h)
#ifndef PA_TIMEVAL_RTCLOCK
#define PA_TIMEVAL_RTCLOCK ((suseconds_t)(1LU << 30))
#endif

namespace fbwl {

struct PulseLoop::Io {
    PulseLoop *loop = nullptr;
    wl_event_source *source = nullptr;
    int fd = -1;
    pa_io_event_cb_t cb = nullptr;
    pa_io_event_destroy_cb_t destroy = nullptr;
    void *userdata = nullptr;
};

struct PulseLoop::Time {
    PulseLoop *loop = nullptr;
    wl_event_source *source = nullptr;
    struct timeval tv {};
    pa_time_event_cb_t cb = nullptr;
    pa_time_event_destroy_cb_t destroy = nullptr;
    void *userdata = nullptr;
};

struct PulseLoop::Defer {
    PulseLoop *loop = nullptr;
    bool enabled = false, dead = false;
    pa_defer_event_cb_t cb = nullptr;
    pa_defer_event_destroy_cb_t destroy = nullptr;
    void *userdata = nullptr;
};

namespace {

uint32_t wlMask(pa_io_event_flags_t f) {
    uint32_t m = 0;
    if (f & PA_IO_EVENT_INPUT)
        m |= WL_EVENT_READABLE;
    if (f & PA_IO_EVENT_OUTPUT)
        m |= WL_EVENT_WRITABLE;
    return m; // hangup and error come always
}

pa_io_event_flags_t paFlags(uint32_t m) {
    int f = PA_IO_EVENT_NULL;
    if (m & WL_EVENT_READABLE)
        f |= PA_IO_EVENT_INPUT;
    if (m & WL_EVENT_WRITABLE)
        f |= PA_IO_EVENT_OUTPUT;
    if (m & WL_EVENT_HANGUP)
        f |= PA_IO_EVENT_HANGUP;
    if (m & WL_EVENT_ERROR)
        f |= PA_IO_EVENT_ERROR;
    return static_cast<pa_io_event_flags_t>(f);
}

// milliseconds from now until tv (on the clock it names), at least 1: a
// timer of 0 is no timer
int msUntil(const struct timeval &tv) {
    bool rt = (tv.tv_usec & PA_TIMEVAL_RTCLOCK) != 0;
    int64_t usec = int64_t(tv.tv_sec) * 1000000 + (tv.tv_usec & ~PA_TIMEVAL_RTCLOCK);
    timespec now;
    clock_gettime(rt ? CLOCK_MONOTONIC : CLOCK_REALTIME, &now);
    int64_t nowUsec = int64_t(now.tv_sec) * 1000000 + now.tv_nsec / 1000;
    int64_t ms = (usec - nowUsec + 999) / 1000;
    return ms < 1 ? 1 : ms > INT32_MAX ? INT32_MAX : static_cast<int>(ms);
}

} // namespace

PulseLoop::PulseLoop(wl_event_loop *loop) : m_loop(loop) {
    m_api.userdata = this;

    m_api.io_new = [](pa_mainloop_api *a, int fd, pa_io_event_flags_t events, pa_io_event_cb_t cb,
                      void *userdata) -> pa_io_event * {
        auto *e = new Io;
        e->loop = self(a);
        e->fd = fd;
        e->cb = cb;
        e->userdata = userdata;
        e->source = wl_event_loop_add_fd(
            e->loop->m_loop, fd, wlMask(events),
            [](int fd, uint32_t mask, void *data) {
                auto *e = static_cast<Io *>(data);
                e->cb(e->loop->api(), reinterpret_cast<pa_io_event *>(e), fd, paFlags(mask), e->userdata);
                return 0;
            },
            e);
        return reinterpret_cast<pa_io_event *>(e);
    };
    m_api.io_enable = [](pa_io_event *pe, pa_io_event_flags_t events) {
        auto *e = reinterpret_cast<Io *>(pe);
        wl_event_source_fd_update(e->source, wlMask(events));
    };
    m_api.io_free = [](pa_io_event *pe) {
        auto *e = reinterpret_cast<Io *>(pe);
        // removing a source in its own callback is fine: wayland frees it
        // after the dispatch
        wl_event_source_remove(e->source);
        if (e->destroy)
            e->destroy(e->loop->api(), pe, e->userdata);
        delete e;
    };
    m_api.io_set_destroy = [](pa_io_event *pe, pa_io_event_destroy_cb_t cb) {
        reinterpret_cast<Io *>(pe)->destroy = cb;
    };

    m_api.time_new = [](pa_mainloop_api *a, const struct timeval *tv, pa_time_event_cb_t cb,
                        void *userdata) -> pa_time_event * {
        auto *e = new Time;
        e->loop = self(a);
        e->cb = cb;
        e->userdata = userdata;
        e->source = wl_event_loop_add_timer(
            e->loop->m_loop,
            [](void *data) {
                auto *e = static_cast<Time *>(data);
                e->cb(e->loop->api(), reinterpret_cast<pa_time_event *>(e), &e->tv, e->userdata);
                return 0;
            },
            e);
        if (tv) {
            e->tv = *tv;
            wl_event_source_timer_update(e->source, msUntil(*tv));
        }
        return reinterpret_cast<pa_time_event *>(e);
    };
    m_api.time_restart = [](pa_time_event *pe, const struct timeval *tv) {
        auto *e = reinterpret_cast<Time *>(pe);
        if (tv) {
            e->tv = *tv;
            wl_event_source_timer_update(e->source, msUntil(*tv));
        } else {
            wl_event_source_timer_update(e->source, 0);
        }
    };
    m_api.time_free = [](pa_time_event *pe) {
        auto *e = reinterpret_cast<Time *>(pe);
        wl_event_source_remove(e->source);
        if (e->destroy)
            e->destroy(e->loop->api(), pe, e->userdata);
        delete e;
    };
    m_api.time_set_destroy = [](pa_time_event *pe, pa_time_event_destroy_cb_t cb) {
        reinterpret_cast<Time *>(pe)->destroy = cb;
    };

    m_api.defer_new = [](pa_mainloop_api *a, pa_defer_event_cb_t cb, void *userdata) -> pa_defer_event * {
        PulseLoop *l = self(a);
        auto d = std::make_unique<Defer>();
        d->loop = l;
        d->enabled = true; // a new defer event is enabled
        d->cb = cb;
        d->userdata = userdata;
        Defer *p = d.get();
        l->m_defers.push_back(std::move(d));
        l->wakeDefers();
        return reinterpret_cast<pa_defer_event *>(p);
    };
    m_api.defer_enable = [](pa_defer_event *pe, int b) {
        auto *d = reinterpret_cast<Defer *>(pe);
        d->enabled = b != 0;
        if (d->enabled)
            d->loop->wakeDefers();
    };
    m_api.defer_free = [](pa_defer_event *pe) {
        auto *d = reinterpret_cast<Defer *>(pe);
        d->dead = true;
        d->enabled = false;
        if (d->destroy)
            d->destroy(d->loop->api(), pe, d->userdata);
        d->loop->reap();
    };
    m_api.defer_set_destroy = [](pa_defer_event *pe, pa_defer_event_destroy_cb_t cb) {
        reinterpret_cast<Defer *>(pe)->destroy = cb;
    };

    m_api.quit = [](pa_mainloop_api *, int) {}; // the compositor's loop ends with the compositor

    // defer events run once in each loop pass while enabled: an eventfd
    // that is readable then (an idle source would run again in the same
    // pass, forever)
    m_deferFd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (m_deferFd >= 0)
        m_deferSource = wl_event_loop_add_fd(m_loop, m_deferFd, WL_EVENT_READABLE, onDefers, this);
}

PulseLoop::~PulseLoop() {
    // the context frees its io and time events itself; defer events left
    m_defers.clear();
    if (m_deferSource)
        wl_event_source_remove(m_deferSource);
    if (m_deferFd >= 0)
        close(m_deferFd);
}

void PulseLoop::wakeDefers() {
    if (m_deferWoken || m_deferFd < 0)
        return;
    m_deferWoken = true;
    uint64_t one = 1;
    ssize_t n = write(m_deferFd, &one, sizeof one);
    (void)n; // a full counter is readable too
}

int PulseLoop::onDefers(int fd, uint32_t, void *data) {
    uint64_t v;
    ssize_t n = read(fd, &v, sizeof v);
    (void)n;
    auto *l = static_cast<PulseLoop *>(data);
    l->m_deferWoken = false;
    l->runDefers();
    return 0;
}

void PulseLoop::runDefers() {
    m_runningDefers = true;
    // callbacks may add, enable, disable and free defer events: new ones
    // wait for the next pass, freed ones are reaped after
    size_t n = m_defers.size();
    auto it = m_defers.begin();
    for (size_t i = 0; i < n && it != m_defers.end(); ++i, ++it) {
        Defer *d = it->get();
        if (d->enabled && !d->dead)
            d->cb(api(), reinterpret_cast<pa_defer_event *>(d), d->userdata);
    }
    m_runningDefers = false;
    reap();
    for (const auto &d : m_defers)
        if (d->enabled) {
            wakeDefers();
            break;
        }
}

void PulseLoop::reap() {
    if (m_runningDefers)
        return;
    m_defers.remove_if([](const std::unique_ptr<Defer> &d) { return d->dead; });
}

} // namespace fbwl
