// Texture.hh - fluxbox textures ("raised gradient vertical bevel1" ...).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "Color.hh"

#include <cairo.h>
#include <string>

namespace fbwl {

class ResourceDB;

struct Texture {
    enum Bevel { Flat, Raised, Sunken };
    enum Kind { Solid, Gradient, ParentRelative, Pixmap };
    enum GradientType {
        Diagonal, CrossDiagonal, Rectangle, Pyramid, PipeCross, Elliptic,
        Horizontal, Vertical
    };

    Kind kind = Solid;
    GradientType gradient = Diagonal;
    Bevel bevel = Flat;
    int bevelType = 1; // 1 or 2
    bool interlaced = false;
    bool invert = false;
    bool tiled = false;
    Color color = Color::rgb(0, 0, 0);
    Color colorTo = Color::rgb(0, 0, 0);
    std::string pixmap; // absolute path once resolved

    // Parses the texture description only (color fields untouched).
    void setFromString(const std::string &desc);

    // Loads "name", "name.color", "name.colorTo", "name.pixmap" from the db.
    // Returns false when "name" itself is not present (colors may still have
    // been loaded). `pixmap_dirs` are searched for relative pixmap names.
    bool load(const ResourceDB &db, const std::string &name,
              const std::string &style_dir = {});

    bool isParentRelative() const { return kind == ParentRelative; }

    // Renders into `cr` at (x, y, w, h) in user space; `scale` is the device
    // scale so gradients and bevels are computed per device pixel.
    void render(cairo_t *cr, double x, double y, double w, double h,
                double scale = 1.0) const;
};

} // namespace fbwl
