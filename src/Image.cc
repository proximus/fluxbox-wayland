// Image.cc - image loading via gdk-pixbuf into cairo surfaces.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Image.hh"

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <map>
#include <tuple>

namespace fbwl {

namespace {

using Key = std::tuple<std::string, int, int>;
std::map<Key, cairo_surface_t *> &cache() {
    static std::map<Key, cairo_surface_t *> c;
    return c;
}

cairo_surface_t *pixbufToSurface(GdkPixbuf *pb) {
    int w = gdk_pixbuf_get_width(pb), h = gdk_pixbuf_get_height(pb);
    int n = gdk_pixbuf_get_n_channels(pb);
    int src_stride = gdk_pixbuf_get_rowstride(pb);
    const guchar *src = gdk_pixbuf_read_pixels(pb);
    bool alpha = gdk_pixbuf_get_has_alpha(pb);

    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    if (cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(s);
        return nullptr;
    }
    cairo_surface_flush(s);
    unsigned char *dst = cairo_image_surface_get_data(s);
    int dst_stride = cairo_image_surface_get_stride(s);
    for (int y = 0; y < h; ++y) {
        const guchar *sp = src + y * src_stride;
        uint32_t *dp = reinterpret_cast<uint32_t *>(dst + y * dst_stride);
        for (int x = 0; x < w; ++x) {
            uint32_t r = sp[0], g = sp[1], b = sp[2], a = alpha ? sp[3] : 255;
            // cairo wants premultiplied alpha
            r = r * a / 255;
            g = g * a / 255;
            b = b * a / 255;
            dp[x] = (a << 24) | (r << 16) | (g << 8) | b;
            sp += n;
        }
    }
    cairo_surface_mark_dirty(s);
    return s;
}

} // namespace

cairo_surface_t *loadImage(const std::string &path, int width, int height) {
    if (path.empty())
        return nullptr;
    Key key{path, width, height};
    auto &c = cache();
    auto it = c.find(key);
    if (it != c.end())
        return it->second ? cairo_surface_reference(it->second) : nullptr;

    GError *err = nullptr;
    GdkPixbuf *pb = nullptr;
    if (width > 0 && height > 0)
        pb = gdk_pixbuf_new_from_file_at_size(path.c_str(), width, height, &err);
    else
        pb = gdk_pixbuf_new_from_file(path.c_str(), &err);
    if (err)
        g_error_free(err);
    cairo_surface_t *s = nullptr;
    if (pb) {
        // honour EXIF orientation for photos used as wallpapers
        GdkPixbuf *rot = gdk_pixbuf_apply_embedded_orientation(pb);
        s = pixbufToSurface(rot ? rot : pb);
        if (rot)
            g_object_unref(rot);
        g_object_unref(pb);
    }
    // Do not cache huge images (wallpapers) to keep memory in check.
    bool cacheable = !s || (cairo_image_surface_get_width(s) * cairo_image_surface_get_height(s) < 512 * 512);
    if (cacheable) {
        if (c.size() > 256)
            clearImageCache();
        c[key] = s ? cairo_surface_reference(s) : nullptr;
    }
    return s;
}

void paintImage(cairo_t *cr, cairo_surface_t *img, double w, double h, FillMode mode) {
    if (!img || w <= 0 || h <= 0)
        return;
    double iw = cairo_image_surface_get_width(img);
    double ih = cairo_image_surface_get_height(img);
    if (iw <= 0 || ih <= 0)
        return;
    cairo_save(cr);
    cairo_rectangle(cr, 0, 0, w, h);
    cairo_clip(cr);
    switch (mode) {
    case FillMode::Tile: {
        cairo_pattern_t *p = cairo_pattern_create_for_surface(img);
        cairo_pattern_set_extend(p, CAIRO_EXTEND_REPEAT);
        cairo_set_source(cr, p);
        cairo_paint(cr);
        cairo_pattern_destroy(p);
        break;
    }
    case FillMode::Center:
        cairo_set_source_surface(cr, img, (w - iw) / 2, (h - ih) / 2);
        cairo_paint(cr);
        break;
    case FillMode::Stretch:
        cairo_scale(cr, w / iw, h / ih);
        cairo_set_source_surface(cr, img, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
        cairo_paint(cr);
        break;
    case FillMode::Aspect:
    case FillMode::Fill: {
        double s = mode == FillMode::Aspect ? std::min(w / iw, h / ih) : std::max(w / iw, h / ih);
        double dw = iw * s, dh = ih * s;
        cairo_translate(cr, (w - dw) / 2, (h - dh) / 2);
        cairo_scale(cr, s, s);
        cairo_set_source_surface(cr, img, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
        cairo_paint(cr);
        break;
    }
    }
    cairo_restore(cr);
}

void clearImageCache() {
    for (auto &[k, s] : cache())
        if (s)
            cairo_surface_destroy(s);
    cache().clear();
}

} // namespace fbwl
