// UserBus.hh - a connection to the user's D-Bus session bus, worked in the
// compositor's event loop: what sd-bus waits for (readable, writable, a
// timeout) becomes event sources. Each user (the system tray, the media
// keys) has its own: closing it ends exactly its own calls (their
// floating slots and contexts).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <string>
#include <systemd/sd-bus.h>

struct wl_event_loop;
struct wl_event_source;

namespace fbwl {

class UserBus {
public:
    // `who` names it in the log ("tray", "media keys"); no session bus:
    // bus() is nullptr (said in the log)
    UserBus(wl_event_loop *loop, const std::string &who);
    ~UserBus();
    UserBus(const UserBus &) = delete;
    UserBus &operator=(const UserBus &) = delete;

    sd_bus *bus() const { return m_bus; }
    // after queueing messages: sent and the answers handled soon
    void flush();
    // let sd-bus work now, then wait for what it needs
    void process();

private:
    void updateEvents();

    wl_event_loop *m_loop;
    std::string m_who;
    sd_bus *m_bus = nullptr;
    wl_event_source *m_fdSource = nullptr, *m_timer = nullptr, *m_idle = nullptr;
};

} // namespace fbwl
