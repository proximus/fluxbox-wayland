// Image.hh - image loading (png, jpg, xpm, svg, ...) via gdk-pixbuf into
// cairo surfaces, with a small cache.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <cairo.h>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace fbwl {

struct CairoSurfaceDeleter {
    void operator()(cairo_surface_t *s) const { if (s) cairo_surface_destroy(s); }
};
using SurfacePtr = std::unique_ptr<cairo_surface_t, CairoSurfaceDeleter>;

// Returns a new reference, or nullptr. When width/height are > 0 the image is
// scaled to fit (keeping aspect) while loading, which is cheap for svg.
cairo_surface_t *loadImage(const std::string &path, int width = 0, int height = 0);

enum class FillMode { Stretch, Center, Tile, Aspect, Fill };
// Paints `img` into the rectangle (0,0,w,h) of `cr` using the given mode.
void paintImage(cairo_t *cr, cairo_surface_t *img, double w, double h, FillMode mode);

void clearImageCache();

// --- window icons ----------------------------------------------------------

// The images of an X11 _NET_WM_ICON property (32 bit CARDINALs: width,
// height, then width*height ARGB pixels without premultiplied alpha,
// repeated for each size). Stops at the first malformed or oversized
// (> 1024 pixels a side) entry.
std::vector<SurfacePtr> parseNetWmIcon(const uint32_t *data, size_t n);

// The best of `images` for a px x px icon (the smallest at least that
// large, else the largest), scaled to fit px x px.
SurfacePtr iconAtSize(const std::vector<SurfacePtr> &images, int px);

// Paints an icon into the square (x, y, side x side), keeping its aspect.
void paintIcon(cairo_t *cr, cairo_surface_t *img, double x, double y, double side);

} // namespace fbwl
