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
// flicker there). On: the rate follows what is drawn everywhere.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <optional>
#include <string>

namespace fbwl {

enum class AdaptiveSyncMode { Off, On, Fullscreen };

// the setting: false/off/no/0, true/on/yes/1, fullscreen (any case); empty:
// the default (Fullscreen); anything else: nullopt
std::optional<AdaptiveSyncMode> parseAdaptiveSyncMode(const std::string &setting);
// what is written for it: "false", "true", "fullscreen"
const char *adaptiveSyncSettingValue(AdaptiveSyncMode m);

struct AdaptiveSyncPlan {
    bool enabled = false; // adaptive sync on in the monitor
    bool steady = false;  // and a frame at every refresh: its highest rate
    bool operator==(const AdaptiveSyncPlan &) const = default;
};
// what a monitor should do now
AdaptiveSyncPlan adaptiveSyncPlan(AdaptiveSyncMode m, bool fullscreenShown);

} // namespace fbwl
