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

// session.screen0.output.<name>.mode: "3840x2160@240" (the refresh rate in
// Hz, decimals allowed, may be left out: "3840x2160" is its highest rate).
struct ModeSetting {
    int width = 0, height = 0;
    int refresh = 0; // mHz, 0: the highest
};
bool parseModeSetting(const std::string &s, ModeSetting &out);
std::string formatModeSetting(const ModeInfo &m); // "3840x2160@239.99", "1024x768" without a rate
// the mode a setting means (refresh within 0.5 Hz), or -1
int findMode(const std::vector<ModeInfo> &modes, const ModeSetting &want);

// "240 Hz", "59.94 Hz": whole numbers when they are within 0.05 Hz
std::string refreshLabel(int mhz);

} // namespace fbwl
