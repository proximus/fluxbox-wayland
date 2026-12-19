// ScreenIdle.cc - switches the monitors off after a time without input.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "ScreenIdle.hh"
#include "Client.hh"
#include "Output.hh"
#include "Server.hh"
#include "Window.hh"

#include <algorithm>

namespace fbwl {

ScreenIdle::ScreenIdle(Server &s) : m_s(s) {
    m_lastActivity = s.nowMsec();
    m_timer = wl_event_loop_add_timer(s.loop, [](void *d) -> int {
        static_cast<ScreenIdle *>(d)->check();
        return 0;
    }, this);
    if (s.idleInhibit)
        m_newInhibitor.connect(&s.idleInhibit->events.new_inhibitor, [this](void *d) {
            auto *inh = static_cast<wlr_idle_inhibitor_v1 *>(d);
            m_inhibitors.push_back(std::make_unique<InhibitorWatch>());
            auto it = std::prev(m_inhibitors.end());
            (*it)->destroy.connect(&inh->events.destroy, [this, it](void *) {
                m_inhibitors.erase(it); // disconnects (Listener destructor)
                // the inhibitor is still in the list while its destroy
                // signal runs: look again a moment later
                if (!m_off)
                    arm(1);
            });
            updateNotifier();
        });
    reconfigure();
}

ScreenIdle::~ScreenIdle() {
    m_newInhibitor.disconnect();
    m_inhibitors.clear();
    if (m_timer)
        wl_event_source_remove(m_timer);
}

void ScreenIdle::reconfigure() {
    m_cfg.timeoutMs = parseIdleMinutes(m_s.config.scr("screenOff"), 10 * 60000, false);
    m_cfg.fullscreenMs = parseIdleMinutes(m_s.config.scr("screenOffFullscreen"), 120 * 60000, true);
    m_cfg.lockMs = parseIdleMinutes(m_s.config.scr("lockAfter"), 0, false);
    check();
}

void ScreenIdle::arm(int64_t ms) {
    if (m_timer)
        wl_event_source_timer_update(m_timer, ms > 0 ? static_cast<int>(std::min<int64_t>(ms, 1 << 30)) : 0);
}

void ScreenIdle::activity() {
    uint32_t now = m_s.nowMsec();
    if (m_ignoreUntil && static_cast<int32_t>(now - m_ignoreUntil) < 0)
        return;
    m_ignoreUntil = 0;
    m_lastActivity = now;
    if (m_off) {
        switchOn();
        check();
    }
    // while on, the timer is not touched for every motion event: when it
    // fires, check() looks at the time of the last input
}

void ScreenIdle::unlocked() {
    // unlocking is the user being back (a password, a fingerprint): the
    // time without input starts now, else it would lock again at once
    m_lastActivity = m_s.nowMsec();
    if (m_off)
        switchOn();
    check();
}

void ScreenIdle::offNow() {
    // time to let go of the mouse (button release, a sensitive mouse on
    // the desk) and of the key
    m_ignoreUntil = m_s.nowMsec() + 3000;
    switchOff();
    check(); // the lock timer goes on while the screen is off
}

void ScreenIdle::check() {
    updateNotifier();
    IdleState st;
    st.idleMs = static_cast<uint32_t>(m_s.nowMsec() - m_lastActivity);
    st.inhibited = inhibited();
    st.fullscreen = fullscreenVisible();
    int64_t next = 0; // the earliest look again, 0: none
    auto soonest = [&next](int64_t ms) {
        if (ms > 0 && (next == 0 || ms < next))
            next = ms;
    };
    // the lock first (also while the screen is off: lockAfter may be the longer one)
    if (!m_s.locked) {
        IdleDecision l = lockDecision(m_cfg, st);
        if (l.offNow) {
            wlr_log(WLR_INFO, "locking after %ld min without input", static_cast<long>(st.idleMs / 60000));
            m_s.lockScreen("idle");
        }
        soonest(l.recheckMs);
        if (l.offNow)
            soonest(5000); // the locker starts: look again (a new one if it did not lock)
    }
    if (!m_off) {
        IdleDecision d = idleDecision(m_cfg, st);
        if (d.offNow) {
            wlr_log(WLR_INFO, "screen off after %ld min without input", static_cast<long>(st.idleMs / 60000));
            switchOff();
        } else {
            soonest(d.recheckMs);
        }
    }
    arm(next);
}

void ScreenIdle::switchOff() {
    if (m_off)
        return;
    m_off = true;
    for (Output *o : m_s.outputs) {
        if (!o->wlr->enabled)
            continue; // switched off by the user (wlr-randr): not ours
        wlr_output_state st;
        wlr_output_state_init(&st);
        wlr_output_state_set_enabled(&st, false);
        if (wlr_output_commit_state(o->wlr, &st))
            m_switchedOff.push_back(o);
        else
            wlr_log(WLR_ERROR, "%s: could not switch off", o->name().c_str());
        wlr_output_state_finish(&st);
    }
}

void ScreenIdle::switchOn() {
    if (!m_off)
        return;
    m_off = false;
    for (Output *o : m_switchedOff) {
        wlr_output_state st;
        wlr_output_state_init(&st);
        wlr_output_state_set_enabled(&st, true);
        if (!wlr_output_commit_state(o->wlr, &st))
            wlr_log(WLR_ERROR, "%s: could not switch on", o->name().c_str());
        wlr_output_state_finish(&st);
        wlr_output_schedule_frame(o->wlr);
    }
    m_switchedOff.clear();
    wlr_log(WLR_INFO, "screen on");
}

void ScreenIdle::outputGone(Output *o) {
    m_switchedOff.erase(std::remove(m_switchedOff.begin(), m_switchedOff.end(), o), m_switchedOff.end());
}

// idle-inhibit only counts while the surface is visible: its window on the
// current workspace, not minimized, the visible tab. (wlroots' output
// enter/leave does not tell: a minimized window still has its outputs.)
static bool inhibitorVisible(wlr_surface *s) {
    if (!s || !s->mapped)
        return false;
    wlr_surface *root = wlr_surface_get_root_surface(s);
    // a popup: its toplevel decides
    for (int depth = 0; depth < 16; ++depth) {
        wlr_xdg_surface *xs = wlr_xdg_surface_try_from_wlr_surface(root);
        if (!xs || xs->role != WLR_XDG_SURFACE_ROLE_POPUP || !xs->popup || !xs->popup->parent)
            break;
        root = wlr_surface_get_root_surface(xs->popup->parent);
    }
    if (wlr_xdg_toplevel *t = wlr_xdg_toplevel_try_from_wlr_surface(root)) {
        auto *c = static_cast<Client *>(t->base->surface->data);
        return c && c->window && c->window->isVisible() && c->window->active() == c;
    }
    if (wlr_layer_surface_v1 *ls = wlr_layer_surface_v1_try_from_wlr_surface(root))
        return ls->surface && ls->surface->mapped;
    return !wl_list_empty(&root->current_outputs); // anything else
}

bool ScreenIdle::inhibited() const {
    // locked: the lock screen is what is visible, not the video behind it
    if (!m_s.idleInhibit || m_s.locked)
        return false;
    wlr_idle_inhibitor_v1 *inh;
    wl_list_for_each(inh, &m_s.idleInhibit->inhibitors, link)
        if (inhibitorVisible(inh->surface))
            return true;
    return false;
}

bool ScreenIdle::fullscreenVisible() const {
    if (m_s.locked)
        return false;
    for (Window *w : m_s.windows)
        if (w->fullscreen && w->isVisible())
            return true;
    return false;
}

void ScreenIdle::updateNotifier() {
    if (m_s.idleNotifier)
        wlr_idle_notifier_v1_set_inhibited(m_s.idleNotifier, inhibited());
}

} // namespace fbwl
