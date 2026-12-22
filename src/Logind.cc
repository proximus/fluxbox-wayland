// Logind.cc - lock the screen before the system sleeps.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Logind.hh"
#include "Server.hh"
#include "StringUtil.hh"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

namespace fbwl {

namespace {
const char *const kLogind = "org.freedesktop.login1";
const char *const kPath = "/org/freedesktop/login1";
const char *const kManager = "org.freedesktop.login1.Manager";
const int kLockWaitMs = 3000; // at most this long before the system may sleep anyway
} // namespace

struct LogindCallbacks {
    static int fd(int, uint32_t, void *d) {
        static_cast<Logind *>(d)->process();
        return 0;
    }
    static int timer(void *d) {
        static_cast<Logind *>(d)->process();
        return 0;
    }
    static int lockTimeout(void *d) {
        auto *l = static_cast<Logind *>(d);
        if (l->m_sleeping)
            l->releaseInhibitor("the lock screen did not come in time");
        return 0;
    }
    static int prepare(sd_bus_message *m, void *d, sd_bus_error *) {
        int start = 0;
        if (sd_bus_message_read(m, "b", &start) >= 0)
            static_cast<Logind *>(d)->prepareForSleep(start != 0);
        return 0;
    }
    static int sessionLock(sd_bus_message *, void *d, sd_bus_error *) {
        static_cast<Logind *>(d)->lockRequested();
        return 0;
    }
    static int sessionReply(sd_bus_message *m, void *d, sd_bus_error *) {
        auto *l = static_cast<Logind *>(d);
        const char *path = nullptr;
        if (sd_bus_message_is_method_error(m, nullptr) || sd_bus_message_read(m, "o", &path) < 0 || !path) {
            wlr_log(WLR_INFO, "logind: not in a logind session, loginctl lock-session does not reach us");
            return 0;
        }
        l->m_session = path;
        // loginctl lock-session (and anything else asking logind to lock)
        sd_bus_match_signal_async(l->m_bus, &l->m_lockMatch, kLogind, path, "org.freedesktop.login1.Session", "Lock",
                                  LogindCallbacks::sessionLock, nullptr, l);
        wlr_log(WLR_INFO, "logind: session %s", path);
        return 0;
    }
    static int inhibitReply(sd_bus_message *m, void *d, sd_bus_error *) {
        auto *l = static_cast<Logind *>(d);
        l->m_asking = false;
        if (sd_bus_message_is_method_error(m, nullptr)) {
            wlr_log(WLR_INFO, "logind: no sleep inhibitor (%s)", sd_bus_message_get_error(m)->message);
            return 0;
        }
        int fd = -1;
        if (sd_bus_message_read(m, "h", &fd) < 0 || fd < 0)
            return 0;
        // the message owns its fd
        int own = fcntl(fd, F_DUPFD_CLOEXEC, 3);
        if (own < 0)
            return 0;
        if (l->m_inhibitFd >= 0 || !l->wanted()) {
            close(own); // not needed (any more)
            return 0;
        }
        l->m_inhibitFd = own;
        wlr_log(WLR_DEBUG, "logind: sleep delayed until the screen is locked");
        return 0;
    }
};

Logind::Logind(Server &s) : m_server(s) {
    m_lockTimeout = wl_event_loop_add_timer(s.loop, LogindCallbacks::lockTimeout, this);
    if (const char *e = getenv("FBWL_LOGIND"); e && strcmp(e, "0") == 0)
        return; // tests: no system bus
    int r = sd_bus_open_system(&m_bus);
    if (r < 0) {
        wlr_log(WLR_INFO, "logind: no system bus (%s), no lock before sleep", strerror(-r));
        m_bus = nullptr;
        return;
    }
    m_fdSource = wl_event_loop_add_fd(s.loop, sd_bus_get_fd(m_bus), WL_EVENT_READABLE, LogindCallbacks::fd, this);
    m_timer = wl_event_loop_add_timer(s.loop, LogindCallbacks::timer, this);
    sd_bus_match_signal_async(m_bus, &m_match, kLogind, kPath, kManager, "PrepareForSleep", LogindCallbacks::prepare,
                              nullptr, this);
    // our session, for its Lock signal and the locked hint
    sd_bus_slot *slot = nullptr;
    if (sd_bus_call_method_async(m_bus, &slot, kLogind, kPath, kManager, "GetSessionByPID",
                                 LogindCallbacks::sessionReply, this, "u", static_cast<uint32_t>(getpid())) >= 0) {
        sd_bus_slot_set_floating(slot, 1);
        sd_bus_slot_unref(slot);
    }
    takeInhibitor();
    updateEvents();
}

Logind::~Logind() {
    releaseInhibitor(nullptr);
    m_match = sd_bus_slot_unref(m_match);
    m_lockMatch = sd_bus_slot_unref(m_lockMatch);
    if (m_fdSource)
        wl_event_source_remove(m_fdSource);
    if (m_timer)
        wl_event_source_remove(m_timer);
    if (m_lockTimeout)
        wl_event_source_remove(m_lockTimeout);
    if (m_bus)
        sd_bus_flush_close_unref(m_bus);
}

bool Logind::wanted() const {
    std::string v = toLower(trim(m_server.config.str("session.lockBeforeSleep", "true")));
    return v != "false" && v != "no" && v != "0" && !trim(m_server.lockCommand()).empty();
}

void Logind::reconfigure() {
    if (!wanted())
        releaseInhibitor(nullptr);
    else if (!m_sleeping)
        takeInhibitor();
}

void Logind::takeInhibitor() {
    if (!m_bus || m_inhibitFd >= 0 || m_asking || !wanted())
        return;
    sd_bus_slot *slot = nullptr;
    int r = sd_bus_call_method_async(m_bus, &slot, kLogind, kPath, kManager, "Inhibit", LogindCallbacks::inhibitReply,
                                     this, "ssss", "sleep", "fluxbox-wayland", "Lock the screen before sleeping",
                                     "delay");
    if (r < 0)
        return;
    sd_bus_slot_set_floating(slot, 1);
    sd_bus_slot_unref(slot);
    m_asking = true;
    wl_event_loop_add_idle(m_server.loop, [](void *d) { static_cast<Logind *>(d)->process(); }, this);
}

void Logind::releaseInhibitor(const char *why) {
    if (m_inhibitFd < 0)
        return;
    if (why)
        wlr_log(WLR_INFO, "logind: the system may sleep now (%s)", why);
    close(m_inhibitFd);
    m_inhibitFd = -1;
}

void Logind::prepareForSleep(bool start) {
    if (start) {
        m_sleeping = true;
        if (!wanted()) {
            releaseInhibitor(nullptr);
            return;
        }
        wlr_log(WLR_INFO, "logind: going to sleep, locking the screen first");
        m_server.lockScreen("before sleep");
        if (m_server.lockShownOnAllOutputs())
            releaseInhibitor("already locked");
        else
            wl_event_source_timer_update(m_lockTimeout, kLockWaitMs);
    } else {
        m_sleeping = false;
        wl_event_source_timer_update(m_lockTimeout, 0);
        takeInhibitor(); // for the next time
    }
}

void Logind::lockShown() {
    if (m_sleeping) {
        wl_event_source_timer_update(m_lockTimeout, 0);
        releaseInhibitor("the screen is locked");
    }
}

void Logind::lockRequested() {
    wlr_log(WLR_INFO, "logind: the session is to be locked (loginctl lock-session)");
    m_server.lockScreen("loginctl lock-session");
}

void Logind::setLockedHint(bool locked) {
    if (!m_bus || m_session.empty())
        return;
    // No callback and no slot: sd-bus sends it as "no reply expected". With a slot but no callback, sd-bus
    // registers a reply handler that is NULL and calls it when logind answers (a crash on every screen lock).
    sd_bus_call_method_async(m_bus, nullptr, kLogind, m_session.c_str(), "org.freedesktop.login1.Session",
                             "SetLockedHint", nullptr, nullptr, "b", locked ? 1 : 0);
    wl_event_loop_add_idle(m_server.loop, [](void *d) { static_cast<Logind *>(d)->process(); }, this);
}

void Logind::process() {
    if (!m_bus)
        return;
    for (int i = 0; i < 100; ++i) {
        int r = sd_bus_process(m_bus, nullptr);
        if (r <= 0) {
            if (r < 0 && r != -EAGAIN) {
                wlr_log(WLR_ERROR, "logind: system bus connection lost (%s)", strerror(-r));
                wl_event_source_remove(m_fdSource);
                m_fdSource = nullptr;
                return;
            }
            break;
        }
    }
    updateEvents();
}

void Logind::updateEvents() {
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

} // namespace fbwl
