// AdaptiveSync.cc - when a monitor wants variable refresh rate.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "AdaptiveSync.hh"

#include "StringUtil.hh"

namespace fbwl {

std::optional<AdaptiveSyncMode> parseAdaptiveSyncMode(const std::string &setting) {
    std::string v = toLower(trim(setting));
    if (v.empty() || v == "fullscreen")
        return AdaptiveSyncMode::Fullscreen;
    if (v == "true" || v == "on" || v == "yes" || v == "1")
        return AdaptiveSyncMode::On;
    if (v == "false" || v == "off" || v == "no" || v == "0")
        return AdaptiveSyncMode::Off;
    return std::nullopt;
}

const char *adaptiveSyncSettingValue(AdaptiveSyncMode m) {
    switch (m) {
    case AdaptiveSyncMode::Off: return "false";
    case AdaptiveSyncMode::On: return "true";
    case AdaptiveSyncMode::Fullscreen: return "fullscreen";
    }
    return "fullscreen";
}

bool adaptiveSyncWanted(AdaptiveSyncMode m, bool fullscreenShown) {
    return m == AdaptiveSyncMode::On || (m == AdaptiveSyncMode::Fullscreen && fullscreenShown);
}

} // namespace fbwl
