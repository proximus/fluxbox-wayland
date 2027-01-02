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
struct Resolution {
    int width = 0, height = 0;
    bool native = false; // the monitor's preferred mode has it
};
// the resolutions of the modes, each once, the largest (in pixels) first,
// of equal size the wider first
std::vector<Resolution> resolutions(const std::vector<ModeInfo> &modes);
// the refresh rates of one resolution, the highest first, each label once:
// a monitor may have two timings of a rate (the LG C1 3840x2160 at 60 Hz
// twice), which are one entry (the preferred timing, else the first; a
// mode is chosen by its size and rate)
std::vector<ModeInfo> refreshRates(const std::vector<ModeInfo> &modes, int width, int height);

// The scale of a monitor without session.screen0.scale, from its
// resolution and size (EDID, mm): about 110 dpi on a desktop monitor, 135 on
// a laptop's own panel (`internal`: closer to the eyes), in steps of 0.25
// from 1 to 3. A 32" 4K monitor (140 dpi) gets 1.25, a 27" 4K 1.5, a 27"
// 1440p 1. 1 when the size is not known or not believable: 0 (headless,
// nested, many projectors), under 10 cm, not the shape of the picture,
// the aspect ratio in cm (160 x 90 or 160 x 100 mm, some TVs) or over 400 dpi.
double autoScale(int widthPx, int heightPx, int widthMm, int heightMm, bool internal);

// session.screen0.output.<name>.transform: normal, 90, 180, 270, flipped,
// flipped-90, flipped-180, flipped-270 (the names wlr-randr uses): the
// wl_output transform (0..7); false for anything else
bool parseTransform(const std::string &s, int &transform);
std::string transformName(int transform);
// .position: "X,Y" (or "X Y"), layout coordinates
bool parsePosition(const std::string &s, int &x, int &y);

} // namespace fbwl
