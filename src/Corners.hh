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

// The radius in logical pixels. fluxbox cuts its corners with an 8x8 pixel
// mask; a quarter circle of 8 cuts as many pixels, and is smooth at any
// scale.
inline constexpr double kCornerRadius = 8.0;
// the radius for a box w x h: smaller in one less than twice as wide or high
double cornerRadius(double w, double h);

// Cuts out (transparent, antialiased) what is outside the round corners
// (radius r) of the box 0,0,w,h, in the context's coordinates. The box may
// be lower than r (a window's handle: the frame's radius, the rest of the
// curve is above it).
void cutCorners(cairo_t *cr, double w, double h, unsigned corners, double r);
// whether x,y (in that box) is cut out
bool inCutCorner(double x, double y, double w, double h, unsigned corners, double r);

} // namespace fbwl
