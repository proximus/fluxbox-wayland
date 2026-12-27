// AdaptiveSync.hh - variable refresh rate (VRR, FreeSync, G-Sync
// Compatible) per monitor: session.screen0.output.<name>.adaptiveSync in
// init-wayland. Fullscreen (the default) has it only while a fullscreen
// window is shown on the monitor (games, video): on the desktop the
// refresh rate stays fixed (OLEDs flicker with VRR at low frame rates).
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
// whether the monitor should have it now
bool adaptiveSyncWanted(AdaptiveSyncMode m, bool fullscreenShown);

} // namespace fbwl
