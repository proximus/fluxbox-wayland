// Corners.hh - fluxbox' round corners (window.roundCorners,
// menu.roundCorners, toolbar.shaped): which corners, cut out of a picture.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <cairo.h>
#include <string>

namespace fbwl {

enum Corner : unsigned { CornerTopLeft = 1, CornerTopRight = 2, CornerBottomLeft = 4, CornerBottomRight = 8 };

// fluxbox' shape places: TopLeft, TopRight, BottomLeft, BottomRight in any
// case and order, anything between ("TopLeft TopRight")
unsigned parseCorners(const std::string &s);
// the other way: "TopLeft TopRight", "" for none
std::string cornersName(unsigned corners);

// The apps file's [RoundCorners] {...}: corner names, a radius, or both, in
// any order ("TopLeft TopRight 12", "8"), or "none" (square). What it does
// not say stays the style's: cornersSet / radius >= 0 say what it says.
// False: a word it does not know (nothing set).
struct RoundCornersRule {
    bool cornersSet = false;
    unsigned corners = 0;
    int radius = -1;
};
bool parseRoundCornersRule(const std::string &value, RoundCornersRule &rule);
// the other way, for Remember: "TopLeft TopRight 12", "none"
std::string roundCornersRuleText(unsigned corners, int radius);

// The default radius in logical pixels. fluxbox cuts its corners with an
// 8x8 pixel mask; a quarter circle of 8 cuts as many pixels, and is smooth
// at any scale. The style can say another (window.roundCorners.radius,
// menu.roundCorners.radius, toolbar.roundCorners.radius, slit.roundCorners.radius).
inline constexpr int kCornerRadius = 8;
// The corners a bar at a fluxbox placement (TopLeft ... RightBottom, any
// case) has away from the screen's edges, as fluxbox' toolbar.shaped
// table: at the start of an edge (TopLeft, LeftTop) the one towards the
// middle, at its end the other, in the middle (BottomCenter) both.
unsigned cornersOffEdges(const std::string &placement);

// the radius `want` (0: square) for a box w x h, smaller in one less than
// twice as wide or high
double cornerRadius(double w, double h, double want);

// Cuts out (transparent, antialiased) what is outside the round corners
// (radius r) of the box 0,0,w,h, in the context's coordinates. The box may
// be lower than r (a window's handle: the frame's radius, the rest of the
// curve is above it).
void cutCorners(cairo_t *cr, double w, double h, unsigned corners, double r);
// Clips to the box x,y,w,h with those corners round (radius r, 0 or less:
// square): the inside of a picture with a border, inset by it, the radius
// less by it, so the border follows the curve all the way round.
void clipRounded(cairo_t *cr, double x, double y, double w, double h, unsigned corners, double r);
// whether x,y (in that box) is cut out
bool inCutCorner(double x, double y, double w, double h, unsigned corners, double r);

// Round corners leave room: how far in from its side a part must start
// whose top (or bottom) is `depth` in from the round edge, for its corner
// to be inside the quarter circle (0 from depth r on).
double cornerInset(double r, double depth);
// For a box x,y,w,h in a picture W x H with those round corners: how much
// it must start later (left) and end earlier (right) for nothing of it to
// be cut off, whole pixels.
void cornerInsets(double W, double H, unsigned corners, double r, double x, double y, double w, double h, int &left,
                  int &right);

} // namespace fbwl
