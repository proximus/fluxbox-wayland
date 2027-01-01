// Corners.cc - fluxbox' round corners, cut out of a picture.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Corners.hh"
#include "StringUtil.hh"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace fbwl {

unsigned parseCorners(const std::string &s) {
    std::string l = toLower(s);
    unsigned c = 0;
    for (auto [name, bit] : {std::pair{"topleft", CornerTopLeft}, std::pair{"topright", CornerTopRight},
                             std::pair{"bottomleft", CornerBottomLeft}, std::pair{"bottomright", CornerBottomRight}})
        if (l.find(name) != std::string::npos)
            c |= bit;
    return c;
}

std::string cornersName(unsigned corners) {
    std::string out;
    for (auto [name, bit] : {std::pair{"TopLeft", CornerTopLeft}, std::pair{"TopRight", CornerTopRight},
                             std::pair{"BottomLeft", CornerBottomLeft}, std::pair{"BottomRight", CornerBottomRight}})
        if (corners & bit)
            out += (out.empty() ? "" : " ") + std::string(name);
    return out;
}

bool parseRoundCornersRule(const std::string &value, RoundCornersRule &rule) {
    RoundCornersRule r;
    for (const std::string &w : splitWs(value)) {
        std::string l = toLower(w);
        if (l == "none") {
            r.cornersSet = true;
            r.corners = 0;
        } else if (!l.empty() && l.find_first_not_of("0123456789") == std::string::npos) {
            r.radius = std::min(atoi(l.c_str()), 100);
        } else if (unsigned c = parseCorners(l); c && toLower(cornersName(c)) == l) {
            // exactly one corner's name, any case
            r.cornersSet = true;
            r.corners |= c;
        } else {
            return false;
        }
    }
    rule = r;
    return true;
}

std::string roundCornersRuleText(unsigned corners, int radius) {
    std::string c = corners ? cornersName(corners) : "none";
    return corners ? c + " " + std::to_string(radius) : c;
}

unsigned cornersOffEdges(const std::string &placement) {
    std::string p = toLower(placement);
    // the edge first, then where along it
    struct Edge {
        const char *name;
        unsigned start, end; // the corners away from it, towards the edge's start (left, top) and end
    };
    static const Edge edges[] = {{"top", CornerBottomLeft, CornerBottomRight},
                                 {"bottom", CornerTopLeft, CornerTopRight},
                                 {"left", CornerTopRight, CornerBottomRight},
                                 {"right", CornerTopLeft, CornerBottomLeft}};
    for (const Edge &e : edges) {
        size_t n = strlen(e.name);
        if (p.compare(0, n, e.name) != 0)
            continue;
        std::string along = p.substr(n);
        if (along == "left" || along == "top")
            return e.end;
        if (along == "right" || along == "bottom")
            return e.start;
        return e.start | e.end;
    }
    return 0;
}

double cornerRadius(double w, double h, double want) { return std::max(0.0, std::min({want, w / 2, h / 2})); }

void cutCorners(cairo_t *cr, double w, double h, unsigned corners, double r) {
    if (!corners || r <= 0)
        return;
    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
    // each corner: from the corner point along the edge to the arc, the arc
    // back to the other edge (the part outside the quarter circle)
    if (corners & CornerTopLeft) {
        cairo_move_to(cr, 0, 0);
        cairo_line_to(cr, r, 0);
        cairo_arc_negative(cr, r, r, r, -M_PI / 2, -M_PI);
        cairo_close_path(cr);
    }
    if (corners & CornerTopRight) {
        cairo_move_to(cr, w, 0);
        cairo_line_to(cr, w, r);
        cairo_arc_negative(cr, w - r, r, r, 0, -M_PI / 2);
        cairo_close_path(cr);
    }
    if (corners & CornerBottomRight) {
        cairo_move_to(cr, w, h);
        cairo_line_to(cr, w - r, h);
        cairo_arc_negative(cr, w - r, h - r, r, M_PI / 2, 0);
        cairo_close_path(cr);
    }
    if (corners & CornerBottomLeft) {
        cairo_move_to(cr, 0, h);
        cairo_line_to(cr, 0, h - r);
        cairo_arc_negative(cr, r, h - r, r, M_PI, M_PI / 2);
        cairo_close_path(cr);
    }
    cairo_fill(cr);
    cairo_restore(cr);
}

double cornerInset(double r, double depth) {
    if (r <= 0 || depth >= r)
        return 0;
    double d = r - std::max(0.0, depth);
    return r - std::sqrt(r * r - d * d);
}

void cornerInsets(double W, double H, unsigned corners, double r, double x, double y, double w, double h, int &left,
                  int &right) {
    double l = 0, rt = 0;
    double top = y, bottom = H - (y + h), rx = W - (x + w);
    if (corners & CornerTopLeft)
        l = std::max(l, cornerInset(r, top) - x);
    if (corners & CornerBottomLeft)
        l = std::max(l, cornerInset(r, bottom) - x);
    if (corners & CornerTopRight)
        rt = std::max(rt, cornerInset(r, top) - rx);
    if (corners & CornerBottomRight)
        rt = std::max(rt, cornerInset(r, bottom) - rx);
    left = static_cast<int>(std::ceil(l));
    right = static_cast<int>(std::ceil(rt));
}

void clipRounded(cairo_t *cr, double x, double y, double w, double h, unsigned corners, double r) {
    r = std::max(0.0, std::min({r, w / 2, h / 2}));
    auto rad = [&](unsigned c) { return corners & c ? r : 0.0; };
    double tl = rad(CornerTopLeft), tr = rad(CornerTopRight), br = rad(CornerBottomRight), bl = rad(CornerBottomLeft);
    cairo_new_path(cr);
    cairo_move_to(cr, x + tl, y);
    cairo_line_to(cr, x + w - tr, y);
    if (tr > 0)
        cairo_arc(cr, x + w - tr, y + tr, tr, -M_PI / 2, 0);
    cairo_line_to(cr, x + w, y + h - br);
    if (br > 0)
        cairo_arc(cr, x + w - br, y + h - br, br, 0, M_PI / 2);
    cairo_line_to(cr, x + bl, y + h);
    if (bl > 0)
        cairo_arc(cr, x + bl, y + h - bl, bl, M_PI / 2, M_PI);
    cairo_line_to(cr, x, y + tl);
    if (tl > 0)
        cairo_arc(cr, x + tl, y + tl, tl, M_PI, 3 * M_PI / 2);
    cairo_close_path(cr);
    cairo_clip(cr);
}

bool inCutCorner(double x, double y, double w, double h, unsigned corners, double r) {
    if (!corners || r <= 0)
        return false;
    auto outside = [r](double dx, double dy) { return dx * dx + dy * dy > r * r; };
    if ((corners & CornerTopLeft) && x < r && y < r)
        return outside(r - x, r - y);
    if ((corners & CornerTopRight) && x > w - r && y < r)
        return outside(x - (w - r), r - y);
    if ((corners & CornerBottomLeft) && x < r && y > h - r)
        return outside(r - x, y - (h - r));
    if ((corners & CornerBottomRight) && x > w - r && y > h - r)
        return outside(x - (w - r), y - (h - r));
    return false;
}

} // namespace fbwl
