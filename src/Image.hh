// Image.hh - image loading (png, jpg, xpm, svg, ...) via gdk-pixbuf into
// cairo surfaces, with a small cache.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <cairo.h>
#include <memory>
#include <string>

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

} // namespace fbwl
