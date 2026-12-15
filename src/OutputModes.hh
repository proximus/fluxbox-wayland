// OutputModes.hh - choosing the initial mode of a monitor.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <string>
#include <vector>

namespace fbwl {

struct ModeInfo {
    int width = 0, height = 0;
    int refresh = 0; // mHz, as in wlroots
    bool preferred = false;
};

enum class ModePolicy {
    Highest,   // preferred resolution at the highest refresh rate (default)
    Preferred, // the mode the monitor marks as preferred
};
ModePolicy parseModePolicy(const std::string &s); // "highest" / "preferred"

// Returns indices into `modes` in the order they should be tried. The first
// one that the output accepts is used; the rest are fallbacks for cables,
// cards or links that cannot drive a mode (e.g. 240 Hz without DSC):
//   1. the preferred resolution, highest refresh first (Highest), or the
//      preferred mode first (Preferred)
//   2. the other refresh rates of the preferred resolution
//   3. all other modes, largest resolution and highest refresh first
std::vector<size_t> modeCandidates(const std::vector<ModeInfo> &modes, ModePolicy policy);

std::string describeMode(const ModeInfo &m); // "3840x2160 @ 240.000 Hz"

} // namespace fbwl
