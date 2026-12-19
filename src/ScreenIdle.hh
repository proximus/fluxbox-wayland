// ScreenIdle.hh - switches the monitors off after a time without input
// (OLED burn-in protection; on X11 the X server did this with DPMS).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "IdlePolicy.hh"
#include "Listener.hh"
#include "wlr.hh"

#include <cstdint>
#include <list>
#include <memory>
#include <vector>

namespace fbwl {

class Server;
class Output;

class ScreenIdle {
public:
    explicit ScreenIdle(Server &s);
    ~ScreenIdle();
    ScreenIdle(const ScreenIdle &) = delete;
    ScreenIdle &operator=(const ScreenIdle &) = delete;

    void activity();      // keyboard or pointer input: back on, timer from now
    void offNow();        // the ScreenOff command / menu: off until the next input
    void reconfigure();   // the settings may have changed
    void lockChanged() { check(); } // locked: look again (screen off goes on)
    void unlocked();                 // the time without input starts again
    void outputGone(Output *o);
    bool off() const { return m_off; }
    const IdleSettings &settings() const { return m_cfg; }

private:
    void check();
    void arm(int64_t ms);
    void switchOff();
    void switchOn();
    bool inhibited() const; // a visible surface asks to stay on
    bool fullscreenVisible() const;
    void updateNotifier();  // tells ext-idle-notify clients (swayidle)

    Server &m_s;
    IdleSettings m_cfg;
    wl_event_source *m_timer = nullptr;
    uint32_t m_lastActivity = 0;
    uint32_t m_ignoreUntil = 0; // after offNow: 3 s of input does not wake
    bool m_off = false;
    std::vector<Output *> m_switchedOff; // only those we switched off come back on
    Listener m_newInhibitor;
    // one per idle inhibitor, removed with it or with us (whichever is first)
    struct InhibitorWatch {
        Listener destroy;
    };
    std::list<std::unique_ptr<InhibitorWatch>> m_inhibitors;
};

} // namespace fbwl
