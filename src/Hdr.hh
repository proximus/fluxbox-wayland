// Hdr.hh - HDR per monitor: session.screen0.output.<name>.hdr in
// init-wayland. On, the monitor gets 10 bit PQ (SMPTE ST 2084) in BT.2020;
// what is drawn in SDR (decorations, menus, the toolbar, SDR programs) is
// converted, its white at 203 cd/m² (ITU-R BT.2408; wlroots' reference).
// It needs a monitor that takes PQ and BT.2020 (its EDID and the
// connector say so) and a renderer that converts (Vulkan).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <optional>
#include <string>

namespace fbwl {

// the setting: true/on/yes/1, false/off/no/0 (any case); empty: off;
// anything else: nullopt
std::optional<bool> parseHdrSetting(const std::string &setting);

// why HDR is not on although it is wanted
enum class HdrBlocker { None, Monitor, Renderer };

struct HdrPlan {
    bool on = false;
    HdrBlocker blocker = HdrBlocker::None; // when wanted and not on
    bool operator==(const HdrPlan &) const = default;
};

// wanted: the setting; monitorCan: it takes PQ and BT.2020; rendererCan:
// the renderer converts to it (an output color transform)
HdrPlan hdrPlan(bool wanted, bool monitorCan, bool rendererCan);

// for the log and the menu: "not supported by this monitor", "needs the
// Vulkan renderer"
const char *hdrBlockerText(HdrBlocker b);

} // namespace fbwl
