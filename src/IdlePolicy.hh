// IdlePolicy.hh - when to switch the monitors off (OLED burn-in protection).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <cstdint>
#include <string>

namespace fbwl {

struct IdleSettings {
    int64_t timeoutMs = 10 * 60000;    // session.screen0.screenOff (minutes), 0: never
    int64_t fullscreenMs = 120 * 60000; // session.screen0.screenOffFullscreen, 0: no, -1: always
    int64_t lockMs = 0;                 // session.screen0.lockAfter (minutes), 0: never
};


// "10" minutes, "0.5", "never"/"0" -> 0; for the fullscreen limit also
// "always" -> -1. Invalid values give `def`.
int64_t parseIdleMinutes(const std::string &s, int64_t def, bool allow_always);

struct IdleState {
    int64_t idleMs = 0;     // since the last keyboard or pointer input
    bool inhibited = false; // a visible surface asks to stay on (video player)
    bool fullscreen = false; // a visible fullscreen window
};

// What to do now: switch off (offNow) or look again in recheckMs (0: no
// timer, i.e. never switch off).
struct IdleDecision {
    bool offNow = false;
    int64_t recheckMs = 0;
};
IdleDecision idleDecision(const IdleSettings &cfg, const IdleState &st);

// When to lock the screen: the same rules as for switching it off (a visible
// video player keeps it unlocked, a fullscreen window up to its limit), with
// lockMs as the timeout.
IdleDecision lockDecision(const IdleSettings &cfg, const IdleState &st);

// --- dimming the toolbar (session.screen0.toolbar.dimAfter / dimLevel) ----

// dimAfter: "10" seconds, "0.5", "0"/"never"/"off"/"" -> 0 (never);
// invalid or negative -> 0; at most a day. In milliseconds.
int64_t parseDimAfter(const std::string &s);
// dimLevel: the brightness while dimmed, "25" or "25%" percent -> 0.25,
// clamped to 0..100; invalid or empty -> `def`.
double parseDimLevel(const std::string &s, double def);
// The fade from `from` to `to` after `elapsedMs` of `durationMs`, eased
// (slow start and end); `to` once it is over.
double fadeValue(double from, double to, int64_t elapsedMs, int64_t durationMs);

} // namespace fbwl
