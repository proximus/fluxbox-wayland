// Hdr.cc - HDR per monitor: the setting and when it can be on.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Hdr.hh"

#include "StringUtil.hh"

namespace fbwl {

std::optional<bool> parseHdrSetting(const std::string &setting) {
    std::string v = toLower(trim(setting));
    if (v.empty() || v == "false" || v == "off" || v == "no" || v == "0")
        return false;
    if (v == "true" || v == "on" || v == "yes" || v == "1")
        return true;
    return std::nullopt;
}

HdrPlan hdrPlan(bool wanted, bool monitorCan, bool rendererCan) {
    if (!wanted)
        return {};
    if (!monitorCan)
        return {false, HdrBlocker::Monitor};
    if (!rendererCan)
        return {false, HdrBlocker::Renderer};
    return {true, HdrBlocker::None};
}

const char *hdrBlockerText(HdrBlocker b) {
    switch (b) {
    case HdrBlocker::Monitor: return "not supported by this monitor";
    case HdrBlocker::Renderer: return "needs the Vulkan renderer";
    case HdrBlocker::None: break;
    }
    return "";
}

} // namespace fbwl
