// Logind.hh - the system side of the session: lock the screen before the
// system sleeps, and when logind asks (loginctl lock-session: the session's
// Lock signal); tell logind whether the session is locked (LockedHint).
// Before sleeping logind sends PrepareForSleep; a "delay" inhibitor (taken
// at the start, again after each wake) holds the sleep until the lock
// screen is shown or a few seconds have passed (logind waits at most
// InhibitDelayMaxSec, 5 s by default).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "wlr.hh"

#include <systemd/sd-bus.h>

#include <string>

namespace fbwl {

class Server;

class Logind {
public:
    explicit Logind(Server &s);
    ~Logind();
    Logind(const Logind &) = delete;
    Logind &operator=(const Logind &) = delete;

    // PrepareForSleep(start): from logind, or from the _sleep test query
    void prepareForSleep(bool start);
    void lockShown();            // the lock screen is on every monitor: let it sleep
    void lockRequested();        // the session's Lock signal (or the _logindlock test query)
    void setLockedHint(bool locked);
    const std::string &sessionPath() const { return m_session; }
    void reconfigure();          // session.lockBeforeSleep may have changed
    bool connected() const { return m_bus != nullptr; }
    bool holdingInhibitor() const { return m_inhibitFd >= 0; }
    bool sleeping() const { return m_sleeping; }

private:
    friend struct LogindCallbacks;
    bool wanted() const;         // lock before sleep, and a lock command
    void takeInhibitor();
    void releaseInhibitor(const char *why);
    void process();
    void updateEvents();

    Server &m_server;
    sd_bus *m_bus = nullptr;
    sd_bus_slot *m_match = nullptr, *m_lockMatch = nullptr;
    std::string m_session; // our logind session's object path
    wl_event_source *m_fdSource = nullptr, *m_timer = nullptr, *m_lockTimeout = nullptr;
    int m_inhibitFd = -1;
    bool m_asking = false;  // an Inhibit call is on its way
    bool m_sleeping = false;
};

} // namespace fbwl
