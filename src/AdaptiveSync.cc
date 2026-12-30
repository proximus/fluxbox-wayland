// AdaptiveSync.cc - when a monitor wants variable refresh rate.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "AdaptiveSync.hh"

#include "StringUtil.hh"

namespace fbwl {

std::optional<AdaptiveSyncMode> parseAdaptiveSyncMode(const std::string &setting) {
    std::string v = toLower(trim(setting));
    if (v.empty() || v == "fullscreen")
        return AdaptiveSyncMode::Fullscreen;
    if (v == "auto")
        return AdaptiveSyncMode::Auto;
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
    case AdaptiveSyncMode::Auto: return "auto";
    }
    return "fullscreen";
}

AdaptiveSyncPlan adaptiveSyncPlan(AdaptiveSyncMode m, bool fullscreenShown) {
    switch (m) {
    case AdaptiveSyncMode::Off: return {false, false};
    case AdaptiveSyncMode::On: return {true, false};
    case AdaptiveSyncMode::Fullscreen:
    case AdaptiveSyncMode::Auto: return {true, !fullscreenShown};
    }
    return {};
}

FrameStep nextFrameStep(const FrameSituation &s) {
    if (s.waiting) {
        if (s.waitingReady)
            return FrameStep::CommitWaiting;
        // not done yet: the refresh on time with the shown frame; not held
        // steady any more (a fullscreen window came): show it, the
        // monitor's own rate now
        return s.steady && s.haveShown ? FrameStep::Repeat : FrameStep::CommitWaiting;
    }
    if (s.needsFrame)
        return s.steady && s.haveShown ? FrameStep::RenderAndWait : FrameStep::Render;
    return s.steady ? FrameStep::Repeat : FrameStep::Idle;
}

} // namespace fbwl
