// Texture.cc - fluxbox textures.
//
// The gradient and bevel algorithms are ported from FbTk/TextureRender.cc
// (fluxbox), which in turn derives from Blackbox' Image.cc:
//
//   Copyright (c) 2002 - 2006 Henrik Kinnunen (fluxgen at fluxbox dot org)
//   Copyright (c) 1997 - 2000 Brad Hughes (bhughes at tcac.net)
//
// Permission is hereby granted, free of charge, to any person obtaining a
// copy of this software and associated documentation files (the "Software"),
// to deal in the Software without restriction, including without limitation
// the rights to use, copy, modify, merge, publish, distribute, sublicense,
// and/or sell copies of the Software, and to permit persons to whom the
// Software is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
// THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
// FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
// DEALINGS IN THE SOFTWARE.
#include "Texture.hh"
#include "Image.hh"
#include "ResourceDB.hh"
#include "StringUtil.hh"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace fbwl {

namespace {

struct RGBA {
    unsigned char r, g, b, a;
};

inline unsigned char bright8(unsigned char c) { return static_cast<unsigned char>(c + (255 - c) / 8); }
inline unsigned char dark75(unsigned char c) { return static_cast<unsigned char>((c * 3) / 4); }
inline void brighten(RGBA &c) { c.r = bright8(c.r); c.g = bright8(c.g); c.b = bright8(c.b); }
inline void darken(RGBA &c) { c.r = dark75(c.r); c.g = dark75(c.g); c.b = dark75(c.b); }

inline void pseudoInterlace(RGBA &c, bool interlace, size_t y) {
    if (!interlace)
        return;
    if (y & 1)
        darken(c);
    else
        brighten(c);
}

template <typename T> int sign(T val) { return (T(0) < val) - (val < T(0)); }

struct Vec2 {
    int x, y;
    int cross(int ox, int oy) const { return (x * oy) - (y * ox); }
};

void prepareLinearTable(size_t size, RGBA *rgba, const Color &from, const Color &to, double scale) {
    const double r = from.r, g = from.g, b = from.b;
    const double dr = (to.r - r) / (double)size;
    const double dg = (to.g - g) / (double)size;
    const double db = (to.b - b) / (double)size;
    for (size_t i = 0; i < size; ++i) {
        rgba[i].r = static_cast<unsigned char>(scale * (r + (i * dr)));
        rgba[i].g = static_cast<unsigned char>(scale * (g + (i * dg)));
        rgba[i].b = static_cast<unsigned char>(scale * (b + (i * db)));
        rgba[i].a = 255;
    }
}

void mirrorRGB(size_t w, RGBA *rgba) {
    RGBA *l = rgba, *r = rgba + w;
    for (--r; l < r; ++l, --r)
        *r = *l;
}

void prepareMirrorTable(size_t size, RGBA *rgba, const Color &from, const Color &to, double scale) {
    size_t half = (size >> 1) + (size & 1);
    prepareLinearTable(half, rgba, from, to, scale);
    mirrorRGB(size, rgba);
}

void renderGradient(Texture::GradientType type, bool il, unsigned w, unsigned h, RGBA *rgba,
                    const Color &from, const Color &to) {
    std::vector<RGBA> buf(w + h + 2);
    RGBA *xg = buf.data();
    RGBA *yg = buf.data() + w;
    size_t i = 0;
    switch (type) {
    case Texture::Horizontal:
        prepareLinearTable(w, xg, from, to, 1.0);
        for (size_t y = 0; y < h; ++y)
            for (size_t x = 0; x < w; ++x, ++i) {
                rgba[i] = xg[x];
                pseudoInterlace(rgba[i], il, y);
            }
        break;
    case Texture::Vertical:
        prepareLinearTable(h, yg, from, to, 1.0);
        for (size_t y = 0; y < h; ++y)
            for (size_t x = 0; x < w; ++x, ++i) {
                rgba[i] = yg[y];
                pseudoInterlace(rgba[i], il, y);
            }
        break;
    case Texture::Pyramid:
        prepareMirrorTable(w, xg, from, to, 0.5);
        prepareMirrorTable(h, yg, from, to, 0.5);
        for (size_t y = 0; y < h; ++y)
            for (size_t x = 0; x < w; ++x, ++i) {
                rgba[i].r = xg[x].r + yg[y].r;
                rgba[i].g = xg[x].g + yg[y].g;
                rgba[i].b = xg[x].b + yg[y].b;
                rgba[i].a = 255;
                pseudoInterlace(rgba[i], il, y);
            }
        break;
    case Texture::Rectangle:
    case Texture::PipeCross: {
        prepareMirrorTable(w, xg, from, to, 1.0);
        prepareMirrorTable(h, yg, from, to, 1.0);
        const Vec2 a = {static_cast<int>(w) - 1, static_cast<int>(h) - 1};
        const Vec2 b = {a.x, -a.y};
        for (int y = 0; y < static_cast<int>(h); ++y)
            for (int x = 0; x < static_cast<int>(w); ++x, ++i) {
                int s = sign(a.cross(x, y)) * sign(b.cross(x, b.y + y));
                bool use_x = type == Texture::Rectangle ? s < 0 : s > 0;
                rgba[i] = use_x ? xg[x] : yg[y];
                pseudoInterlace(rgba[i], il, y);
            }
        break;
    }
    case Texture::Elliptic: {
        const double r = to.r, g = to.g, b = to.b;
        const double dr = r - from.r, dg = g - from.g, db = b - from.b;
        const double w2 = w / 2.0, h2 = h / 2.0;
        const double sw = 1.0 / (w2 * w2), sh = 1.0 / (h2 * h2);
        for (int y = 0; y < static_cast<int>(h); ++y)
            for (int x = 0; x < static_cast<int>(w); ++x, ++i) {
                double _x = x - w2, _y = y - h2;
                double d = ((_x * _x * sw) + (_y * _y * sh)) / 2.0;
                rgba[i].r = static_cast<unsigned char>(std::clamp(r - (d * dr), 0.0, 255.0));
                rgba[i].g = static_cast<unsigned char>(std::clamp(g - (d * dg), 0.0, 255.0));
                rgba[i].b = static_cast<unsigned char>(std::clamp(b - (d * db), 0.0, 255.0));
                rgba[i].a = 255;
                pseudoInterlace(rgba[i], il, y);
            }
        break;
    }
    case Texture::CrossDiagonal:
    case Texture::Diagonal:
        if (type == Texture::CrossDiagonal)
            prepareLinearTable(w, xg, to, from, 0.5);
        else
            prepareLinearTable(w, xg, from, to, 0.5);
        prepareLinearTable(h, yg, from, to, 0.5);
        for (size_t y = 0; y < h; ++y)
            for (size_t x = 0; x < w; ++x, ++i) {
                rgba[i].r = xg[x].r + yg[y].r;
                rgba[i].g = xg[x].g + yg[y].g;
                rgba[i].b = xg[x].b + yg[y].b;
                rgba[i].a = 255;
                pseudoInterlace(rgba[i], il, y);
            }
        break;
    }
}

void renderBevel1(unsigned width, unsigned height, RGBA *rgba) {
    if (!(width > 2 && height > 2))
        return;
    const size_t s = width * height;
    size_t i;
    for (i = 0; i < width + 1; ++i)
        brighten(rgba[i]);
    for (i = 2 * width - 1; i < s - width; i += width) {
        darken(rgba[i]);
        brighten(rgba[i + 1]);
    }
    for (i = s - width + 1; i < s; ++i)
        darken(rgba[i]);
    darken(rgba[i - 1]);
    darken(rgba[i - width]);
}

void renderBevel2(unsigned width, unsigned height, RGBA *rgba) {
    if (!(width > 4 && height > 4))
        return;
    const size_t s = width * height;
    size_t i;
    for (i = (width + 1); i < ((2 * width) - 2); i++)
        brighten(rgba[i]);
    for (; i < (s - (2 * width) - 1); i += width) {
        darken(rgba[i]);
        brighten(rgba[i + 3]);
    }
    for (i = (s - (2 * width)) + 2; i < ((s - width) - 1); ++i)
        darken(rgba[i]);
}

void invertRGB(size_t n, RGBA *rgba) {
    std::reverse(rgba, rgba + n);
}

// Solid bevel lines like FbTk's drawBevelRectangle
void solidBevel(unsigned w, unsigned h, RGBA *rgba, const Texture &t) {
    RGBA hi{t.color.brighter().r, t.color.brighter().g, t.color.brighter().b, 255};
    RGBA lo{t.color.darker().r, t.color.darker().g, t.color.darker().b, 255};
    if (t.bevel == Texture::Sunken)
        std::swap(hi, lo);
    int inset = t.bevelType == 2 ? 1 : 0;
    if (t.bevelType == 2 && !(w > 2 && h > 2))
        return;
    if (!(w > 1 && h > 1))
        return;
    unsigned x1 = inset, y1 = inset, x2 = w - 1 - inset, y2 = h - 1 - inset;
    for (unsigned x = x1; x <= x2; ++x) {
        rgba[y1 * w + x] = hi; // top
        rgba[y2 * w + x] = lo; // bottom
    }
    for (unsigned y = y1; y <= y2; ++y) {
        rgba[y * w + x1] = hi; // left
        rgba[y * w + x2] = lo; // right
    }
}

} // namespace

void Texture::setFromString(const std::string &desc) {
    const std::string t = toLower(desc);
    const char *ts = t.c_str();
    interlaced = invert = tiled = false;
    bevel = Flat;
    bevelType = 1;
    if (strstr(ts, "parentrelative")) {
        kind = ParentRelative;
        return;
    }
    if (strstr(ts, "gradient")) {
        kind = Gradient;
        if (strstr(ts, "crossdiagonal"))
            gradient = CrossDiagonal;
        else if (strstr(ts, "rectangle"))
            gradient = Rectangle;
        else if (strstr(ts, "pyramid"))
            gradient = Pyramid;
        else if (strstr(ts, "pipecross"))
            gradient = PipeCross;
        else if (strstr(ts, "elliptic"))
            gradient = Elliptic;
        else if (strstr(ts, "diagonal"))
            gradient = Diagonal;
        else if (strstr(ts, "horizontal"))
            gradient = Horizontal;
        else if (strstr(ts, "vertical"))
            gradient = Vertical;
        else
            gradient = Diagonal;
    } else if (strstr(ts, "pixmap")) {
        kind = Pixmap;
    } else {
        kind = Solid;
    }
    if (strstr(ts, "raised"))
        bevel = Raised;
    else if (strstr(ts, "sunken"))
        bevel = Sunken;
    else
        bevel = Flat;
    if (bevel != Flat)
        bevelType = strstr(ts, "bevel2") ? 2 : 1;
    invert = strstr(ts, "invert") != nullptr;
    interlaced = strstr(ts, "interlaced") != nullptr;
    tiled = strstr(ts, "tiled") != nullptr;
}

bool Texture::load(const ResourceDB &db, const std::string &name, const std::string &style_dir) {
    auto desc = db.get(name);
    if (desc)
        setFromString(*desc);
    if (auto c = db.get(name + ".color"))
        if (auto col = Color::parse(*c))
            color = *col;
    if (auto c = db.get(name + ".colorTo"))
        if (auto col = Color::parse(*c))
            colorTo = *col;
    if (auto p = db.get(name + ".pixmap")) {
        std::string path = expandPath(*p);
        if (!path.empty() && path[0] != '/' && !style_dir.empty()) {
            for (const std::string &cand : {style_dir + "/pixmaps/" + path, style_dir + "/" + path}) {
                if (fileExists(cand)) {
                    path = cand;
                    break;
                }
            }
        }
        if (fileExists(path)) {
            pixmap = path;
            if (!desc || kind != ParentRelative)
                kind = Pixmap;
        }
    }
    return desc.has_value();
}

void Texture::render(cairo_t *cr, double x, double y, double w, double h, double scale) const {
    if (kind == ParentRelative || w <= 0 || h <= 0)
        return;

    if (kind == Pixmap) {
        if (cairo_surface_t *img = loadImage(pixmap)) {
            cairo_save(cr);
            cairo_translate(cr, x, y);
            paintImage(cr, img, w, h, tiled ? FillMode::Tile : FillMode::Stretch);
            cairo_restore(cr);
            cairo_surface_destroy(img);
            return;
        }
    }

    unsigned pw = static_cast<unsigned>(std::lround(w * scale));
    unsigned ph = static_cast<unsigned>(std::lround(h * scale));
    if (pw == 0 || ph == 0)
        return;

    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pw, ph);
    if (cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(s);
        return;
    }
    cairo_surface_flush(s);
    std::vector<RGBA> px(static_cast<size_t>(pw) * ph);

    if (kind == Gradient) {
        const Color *from = &color, *to = &colorTo;
        bool inv = invert;
        if (bevel == Sunken) {
            std::swap(from, to);
            inv = !inv;
        }
        renderGradient(gradient, interlaced, pw, ph, px.data(), *from, *to);
        if (bevel != Flat) {
            if (bevelType == 2)
                renderBevel2(pw, ph, px.data());
            else
                renderBevel1(pw, ph, px.data());
        }
        if (inv)
            invertRGB(px.size(), px.data());
    } else {
        RGBA c{color.r, color.g, color.b, 255};
        std::fill(px.begin(), px.end(), c);
        if (interlaced) {
            RGBA c2{colorTo.r, colorTo.g, colorTo.b, 255};
            for (unsigned yy = 0; yy < ph; yy += 2)
                std::fill(px.begin() + yy * pw, px.begin() + (yy + 1) * pw, c2);
        }
        if (bevel != Flat)
            solidBevel(pw, ph, px.data(), *this);
    }

    unsigned char *data = cairo_image_surface_get_data(s);
    int stride = cairo_image_surface_get_stride(s);
    for (unsigned yy = 0; yy < ph; ++yy) {
        uint32_t *row = reinterpret_cast<uint32_t *>(data + yy * stride);
        for (unsigned xx = 0; xx < pw; ++xx) {
            const RGBA &p = px[yy * pw + xx];
            row[xx] = 0xff000000u | (uint32_t(p.r) << 16) | (uint32_t(p.g) << 8) | p.b;
        }
    }
    cairo_surface_mark_dirty(s);

    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, 1.0 / scale, 1.0 / scale);
    cairo_set_source_surface(cr, s, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_NEAREST);
    cairo_rectangle(cr, 0, 0, pw, ph);
    cairo_fill(cr);
    cairo_restore(cr);
    cairo_surface_destroy(s);
}

} // namespace fbwl
