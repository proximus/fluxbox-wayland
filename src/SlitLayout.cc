// SlitLayout.cc - where the slit and its dock apps go.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "SlitLayout.hh"
#include "StringUtil.hh"

#include <algorithm>

namespace fbwl {

namespace {
const char *const kNames[] = {"TopLeft",    "TopCenter",  "TopRight",   "BottomLeft",
                              "BottomCenter", "BottomRight", "LeftTop",    "LeftCenter",
                              "LeftBottom", "RightTop",   "RightCenter", "RightBottom"};
}

bool parseSlitPlacement(const std::string &s, SlitPlacement &out) {
    std::string v = toLower(trim(s));
    for (int i = 0; i < 12; ++i)
        if (v == toLower(kNames[i])) {
            out = static_cast<SlitPlacement>(i);
            return true;
        }
    return false;
}

const char *slitPlacementName(SlitPlacement p) { return kNames[static_cast<int>(p)]; }

bool slitVertical(SlitPlacement p) { return p >= SlitPlacement::LeftTop; }

SlitGeometry layoutSlit(SlitPlacement p, const SlitRect &o, const std::vector<std::pair<int, int>> &sizes,
                        int border, int bevel, int peek) {
    SlitGeometry g;
    border = std::max(0, border);
    bevel = std::max(0, bevel);
    if (sizes.empty())
        return g;
    bool vert = slitVertical(p);
    // inner size: the dock apps in a row (or column) with the bevel around and between them
    int along = bevel, across = 0;
    for (auto [w, h] : sizes) {
        along += (vert ? h : w) + bevel;
        across = std::max(across, vert ? w : h);
    }
    across += 2 * bevel;
    int iw = vert ? across : along, ih = vert ? along : across;
    int fw = iw + 2 * border, fh = ih + 2 * border;

    int x = o.x, y = o.y;
    auto center = [](int pos, int len, int frame) { return pos + (len - frame) / 2; };
    auto end = [](int pos, int len, int frame) { return pos + len - frame; };
    switch (p) {
    case SlitPlacement::TopLeft:      x = o.x;                  y = o.y; break;
    case SlitPlacement::TopCenter:    x = center(o.x, o.w, fw); y = o.y; break;
    case SlitPlacement::TopRight:     x = end(o.x, o.w, fw);    y = o.y; break;
    case SlitPlacement::BottomLeft:   x = o.x;                  y = end(o.y, o.h, fh); break;
    case SlitPlacement::BottomCenter: x = center(o.x, o.w, fw); y = end(o.y, o.h, fh); break;
    case SlitPlacement::BottomRight:  x = end(o.x, o.w, fw);    y = end(o.y, o.h, fh); break;
    case SlitPlacement::LeftTop:      x = o.x;                  y = o.y; break;
    case SlitPlacement::LeftCenter:   x = o.x;                  y = center(o.y, o.h, fh); break;
    case SlitPlacement::LeftBottom:   x = o.x;                  y = end(o.y, o.h, fh); break;
    case SlitPlacement::RightTop:     x = end(o.x, o.w, fw);    y = o.y; break;
    case SlitPlacement::RightCenter:  x = end(o.x, o.w, fw);    y = center(o.y, o.h, fh); break;
    case SlitPlacement::RightBottom:  x = end(o.x, o.w, fw);    y = end(o.y, o.h, fh); break;
    }
    g.frame = {x, y, fw, fh};

    // dock apps: centred across, one after the other along
    int pos = bevel;
    for (auto [w, h] : sizes) {
        SlitRect r;
        if (vert) {
            r = {x + border + (iw - w) / 2, y + border + pos, w, h};
            pos += h + bevel;
        } else {
            r = {x + border + pos, y + border + (ih - h) / 2, w, h};
            pos += w + bevel;
        }
        g.items.push_back(r);
    }

    // auto hidden: slid off its edge, `peek` pixels (or the border) left
    int keep = std::max(peek, border);
    g.hidden = g.frame;
    if (p <= SlitPlacement::TopRight)
        g.hidden.y = o.y - fh + keep, g.strutTop = fh;
    else if (p <= SlitPlacement::BottomRight)
        g.hidden.y = o.y + o.h - keep, g.strutBottom = fh;
    else if (p <= SlitPlacement::LeftBottom)
        g.hidden.x = o.x - fw + keep, g.strutLeft = fw;
    else
        g.hidden.x = o.x + o.w - keep, g.strutRight = fw;
    return g;
}

} // namespace fbwl
