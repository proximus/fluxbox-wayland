// UserBus.cc - a D-Bus session bus connection in the event loop.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "UserBus.hh"

#include "wlr.hh"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <poll.h>

namespace fbwl {

UserBus::UserBus(wl_event_loop *loop, const std::string &who) : m_loop(loop), m_who(who) {
    int r = sd_bus_open_user(&m_bus);
    if (r < 0) {
        wlr_log(WLR_INFO, "%s: no D-Bus session bus (%s)", m_who.c_str(), strerror(-r));
        m_bus = nullptr;
        return;
    }
    m_fdSource = wl_event_loop_add_fd(
        loop, sd_bus_get_fd(m_bus), WL_EVENT_READABLE,
        [](int, uint32_t, void *d) {
            static_cast<UserBus *>(d)->process();
            return 0;
        },
        this);
    m_timer = wl_event_loop_add_timer(
        loop,
        [](void *d) {
            static_cast<UserBus *>(d)->process();
            return 0;
        },
        this);
    updateEvents();
}

UserBus::~UserBus() {
    if (m_idle)
        wl_event_source_remove(m_idle);
    if (m_fdSource)
        wl_event_source_remove(m_fdSource);
    if (m_timer)
        wl_event_source_remove(m_timer);
    if (m_bus)
        sd_bus_flush_close_unref(m_bus); // frees the floating slots (and their contexts)
}

void UserBus::process() {
    if (!m_bus || !m_fdSource)
        return;
    for (int i = 0; i < 1000; ++i) { // bounded: keep the compositor responsive
        int r = sd_bus_process(m_bus, nullptr);
        if (r <= 0) {
            if (r < 0 && r != -EAGAIN) {
                wlr_log(WLR_ERROR, "%s: D-Bus connection lost (%s)", m_who.c_str(), strerror(-r));
                // stop listening; its users keep what they have
                wl_event_source_remove(m_fdSource);
                m_fdSource = nullptr;
                return;
            }
            break;
        }
    }
    updateEvents();
}

void UserBus::updateEvents() {
    if (!m_bus || !m_fdSource)
        return;
    int ev = sd_bus_get_events(m_bus);
    uint32_t mask = 0;
    if (ev & POLLIN)
        mask |= WL_EVENT_READABLE;
    if (ev & POLLOUT)
        mask |= WL_EVENT_WRITABLE;
    wl_event_source_fd_update(m_fdSource, mask);
    uint64_t usec = 0;
    if (sd_bus_get_timeout(m_bus, &usec) >= 0 && usec != UINT64_MAX) {
        timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        uint64_t now_us = uint64_t(now.tv_sec) * 1000000 + now.tv_nsec / 1000;
        int ms = usec <= now_us ? 1 : static_cast<int>(std::min<uint64_t>((usec - now_us + 999) / 1000, 1 << 30));
        wl_event_source_timer_update(m_timer, ms);
    } else {
        wl_event_source_timer_update(m_timer, 0);
    }
}

void UserBus::flush() {
    // what was queued goes out when the bus is writable; process() also
    // handles the answers that may already be there
    if (m_bus && !m_idle)
        m_idle = wl_event_loop_add_idle(
            m_loop,
            [](void *d) {
                auto *b = static_cast<UserBus *>(d);
                b->m_idle = nullptr;
                b->process();
            },
            this);
}

} // namespace fbwl
