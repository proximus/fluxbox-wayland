// AdaptiveSync.hh - variable refresh rate (VRR, FreeSync, G-Sync
// Compatible) per monitor: session.screen0.output.<name>.adaptiveSync in
// init-wayland.
//
// Fullscreen (the default) gives games and video their own rate and keeps
// the desktop at the monitor's highest one: adaptive sync stays switched on
// (switching it makes many monitors go black for a second while they
// resync), and while no fullscreen window is shown on the monitor it gets
// a frame at every refresh, the last one again when nothing changed
// (with VRR an idle desktop would drop to the bottom of the range: OLEDs
// flicker there). Auto: the same, only for a fullscreen window that says
// it shows a game (content-type-v1); another one (a video, a browser, a
// terminal) is held steady like the desktop: a video's 24, 30 or 60 frames
// a second fit evenly into a high rate (240 Hz), and with its own rate an
// OLED flickers at the low one (24 fps: 48 Hz). On: the rate follows what
// is drawn everywhere.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <optional>
#include <string>

namespace fbwl {

enum class AdaptiveSyncMode { Off, On, Fullscreen, Auto };

// the setting: false/off/no/0, true/on/yes/1, fullscreen, auto (any case);
// empty: the default (Fullscreen); anything else: nullopt
std::optional<AdaptiveSyncMode> parseAdaptiveSyncMode(const std::string &setting);
// what is written for it: "false", "true", "fullscreen", "auto"
const char *adaptiveSyncSettingValue(AdaptiveSyncMode m);

struct AdaptiveSyncPlan {
    bool enabled = false; // adaptive sync on in the monitor
    bool steady = false;  // and a frame at every refresh: its highest rate
    bool operator==(const AdaptiveSyncPlan &) const = default;
};
// what a monitor should do now; fullscreenShown: a fullscreen window shown
// on it that gets its own rate (Fullscreen: any, Auto: a game)
AdaptiveSyncPlan adaptiveSyncPlan(AdaptiveSyncMode m, bool fullscreenShown);

// Held steady, a new frame is shown only once the GPU has drawn it: until
// then the shown one again at each refresh. With adaptive sync the monitor
// waits for a frame that is late (the GPU busy with a game): that refresh
// is slower and an OLED flickers; a frame that waits for the next refresh
// keeps every refresh on time.
enum class FrameStep {
    Idle,          // nothing to do (not held steady, nothing new)
    Repeat,        // the shown frame again
    Render,        // a new frame, committed at once
    RenderAndWait, // a new frame, kept until the GPU is done; the shown one again now
    CommitWaiting, // the kept frame: the GPU is done
};
struct FrameSituation {
    bool steady = false;       // held steady now (adaptive sync on, no fullscreen window, not switching it)
    bool haveShown = false;    // our frame on the screen, to show again
    bool needsFrame = false;   // something new to draw
    bool waiting = false;      // a frame kept for the GPU
    bool waitingReady = false; // and the GPU is done with it
};
// what to do at a refresh; Render(AndWait): whether it waits is known once
// it is drawn (a renderer without fences: at once)
FrameStep nextFrameStep(const FrameSituation &s);

} // namespace fbwl
