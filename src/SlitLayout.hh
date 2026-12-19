// SlitLayout.hh - where the slit and its dock apps go (fluxbox' Slit
// placement): pure geometry, unit tested without a compositor.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <string>
#include <vector>

namespace fbwl {

// session.screen0.slit.placement: the edge first, then where along it.
// Left* / Right* stack the dock apps vertically, Top* / Bottom*
// horizontally (fluxbox 1.3: the direction follows the placement).
enum class SlitPlacement {
    TopLeft, TopCenter, TopRight,
    BottomLeft, BottomCenter, BottomRight,
    LeftTop, LeftCenter, LeftBottom,
    RightTop, RightCenter, RightBottom,
};
// "RightBottom" (any case); unknown -> false (keep the default)
bool parseSlitPlacement(const std::string &s, SlitPlacement &out);
const char *slitPlacementName(SlitPlacement p);
bool slitVertical(SlitPlacement p);

struct SlitRect {
    int x = 0, y = 0, w = 0, h = 0;
    bool operator==(const SlitRect &o) const { return x == o.x && y == o.y && w == o.w && h == o.h; }
};

struct SlitGeometry {
    SlitRect frame;              // the slit, borders included, in layout coordinates
    SlitRect hidden;             // the same when auto hidden: all but `peek` pixels off the edge
    std::vector<SlitRect> items; // each dock app (absolute), in order
    // the space it takes at its edge (0 when it has no dock apps)
    int strutTop = 0, strutBottom = 0, strutLeft = 0, strutRight = 0;
};

// The dock apps' sizes in order, the monitor (x, y, w, h), the style's
// border and bevel width (the gap around and between the dock apps).
// No dock apps: an empty frame (w = h = 0).
SlitGeometry layoutSlit(SlitPlacement p, const SlitRect &output, const std::vector<std::pair<int, int>> &sizes,
                        int border, int bevel, int peek = 2);

} // namespace fbwl
