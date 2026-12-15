// ResizeDirection.cc - which edges "StartResizing <arg>" resizes.
//
// Ported from fluxbox (src/Window.cc FluxboxWindow::getResizeDirection and
// src/CurrentWindowCmd.cc StartResizingCmd::parse):
//   Copyright (c) 2001 - 2015 the fluxbox developers
// MIT license, see COPYING.
#include "ResizeDirection.hh"
#include "StringUtil.hh"

#include <cstdlib>
#include <vector>

namespace fbwl {

namespace {

struct TestCornerHelper {
    int corner_size_px, corner_size_pc;
    bool operator()(int xy, int wh) const {
        // the % checking must be right: 0% must fail, 100% must succeed
        return xy < corner_size_px || 100 * xy < corner_size_pc * wh;
    }
};

uint32_t edgeOrCorner(int x, int y, int w, int h, int corner_px, int corner_pc) {
    int cx = w / 2, cy = h / 2;
    TestCornerHelper test_corner = {corner_px, corner_pc};
    if (x < cx && test_corner(x, cx)) {
        if (y < cy && test_corner(y, cy))
            return EDGE_LEFT | EDGE_TOP;
        else if (test_corner(h - y - 1, h - cy))
            return EDGE_LEFT | EDGE_BOTTOM;
    } else if (test_corner(w - x - 1, w - cx)) {
        if (y < cy && test_corner(y, cy))
            return EDGE_RIGHT | EDGE_TOP;
        else if (test_corner(h - y - 1, h - cy))
            return EDGE_RIGHT | EDGE_BOTTOM;
    }
    // not a corner; the nearest edge instead
    if (cy - std::abs(y - cy) < cx - std::abs(x - cx))
        return y > cy ? EDGE_BOTTOM : EDGE_TOP;
    return x > cx ? EDGE_RIGHT : EDGE_LEFT;
}

} // namespace

uint32_t resizeEdgesFor(const std::string &args, int x, int y, int w, int h, uint32_t fallback) {
    std::vector<std::string> tokens = splitWs(toLower(args));
    if (tokens.empty())
        return fallback;
    const std::string &a = tokens[0];
    if (a == "topleft") return EDGE_TOP | EDGE_LEFT;
    if (a == "top") return EDGE_TOP;
    if (a == "topright") return EDGE_TOP | EDGE_RIGHT;
    if (a == "left") return EDGE_LEFT;
    if (a == "right") return EDGE_RIGHT;
    if (a == "bottomleft") return EDGE_BOTTOM | EDGE_LEFT;
    if (a == "bottom") return EDGE_BOTTOM;
    if (a == "bottomright") return EDGE_BOTTOM | EDGE_RIGHT;
    int corner_px = 0, corner_pc = 0;
    if (a == "nearestcorner" || a == "center") {
        // fluxbox' Center resizes symmetrically; the nearest corner is the
        // closest approximation
        corner_pc = 100;
    } else if (a == "nearestedge") {
        // corner size 0: always an edge
    } else if (a == "nearestcorneroredge") {
        // optional corner size: <px> [<pc>] or <pc>%, default 50 px / 30 %
        if (tokens.size() > 1) {
            const std::string &s1 = tokens[1];
            if (!s1.empty() && s1.back() == '%') {
                corner_pc = std::atoi(s1.c_str());
            } else {
                corner_px = std::atoi(s1.c_str());
                if (tokens.size() > 2)
                    corner_pc = std::atoi(tokens[2].c_str());
            }
        } else {
            corner_px = 50;
            corner_pc = 30;
        }
    } else {
        return fallback; // unknown argument
    }
    return edgeOrCorner(x, y, w, h, corner_px, corner_pc);
}

} // namespace fbwl
