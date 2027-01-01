// SceneImage.cc - a scene graph node showing a cairo drawn image.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "SceneImage.hh"
#include "Corners.hh"

#include <cmath>

namespace fbwl {

namespace {

struct CairoBuffer {
    wlr_buffer base;
    cairo_surface_t *surface;
};

void cbDestroy(wlr_buffer *b) {
    CairoBuffer *cb = wl_container_of(b, cb, base);
    cairo_surface_destroy(cb->surface);
    delete cb;
}

bool cbBegin(wlr_buffer *b, uint32_t flags, void **data, uint32_t *format, size_t *stride) {
    CairoBuffer *cb = wl_container_of(b, cb, base);
    if (flags & WLR_BUFFER_DATA_PTR_ACCESS_WRITE)
        return false;
    *data = cairo_image_surface_get_data(cb->surface);
    *format = DRM_FORMAT_ARGB8888;
    *stride = static_cast<size_t>(cairo_image_surface_get_stride(cb->surface));
    return true;
}

void cbEnd(wlr_buffer *) {}

const wlr_buffer_impl cairo_buffer_impl = {
    .destroy = cbDestroy,
    .get_dmabuf = nullptr,
    .get_shm = nullptr,
    .begin_data_ptr_access = cbBegin,
    .end_data_ptr_access = cbEnd,
};

} // namespace

wlr_buffer *bufferFromCairo(cairo_surface_t *surface) {
    auto *cb = new CairoBuffer{};
    cb->surface = cairo_surface_reference(surface);
    cairo_surface_flush(surface);
    wlr_buffer_init(&cb->base, &cairo_buffer_impl, cairo_image_surface_get_width(surface),
                    cairo_image_surface_get_height(surface));
    return &cb->base;
}

const wlr_addon_interface SceneImage::s_addonImpl = {"fbwl_scene_image", SceneImage::addonDestroy};

SceneImage::SceneImage(wlr_scene_tree *parent) {
    m_buffer = wlr_scene_buffer_create(parent, nullptr);
    m_addon.image = this;
    wlr_addon_init(&m_addon.addon, &m_buffer->node.addons, m_buffer, &s_addonImpl);
    m_buffer->point_accepts_input = acceptsInput;
}

SceneImage::~SceneImage() {
    if (m_buffer) {
        wlr_addon_finish(&m_addon.addon);
        wlr_scene_node_destroy(&m_buffer->node);
    }
}

void SceneImage::addonDestroy(wlr_addon *a) {
    auto *ad = reinterpret_cast<Addon *>(a);
    wlr_addon_finish(a);
    ad->image->m_buffer = nullptr;
}

// not in a cut out corner: a click there goes through
bool SceneImage::acceptsInput(wlr_scene_buffer *b, double *sx, double *sy) {
    wlr_addon *a = wlr_addon_find(&b->node.addons, b, &s_addonImpl);
    if (!a)
        return true;
    const SceneImage *img = reinterpret_cast<Addon *>(a)->image;
    return !inCutCorner(*sx, *sy, img->m_w, img->m_h, img->m_corners, img->m_radius);
}

wlr_scene_node *SceneImage::node() { return &m_buffer->node; }

void SceneImage::draw(int w, int h, double scale, const std::function<void(cairo_t *)> &paint) {
    m_w = w;
    m_h = h;
    if (w <= 0 || h <= 0) {
        clear();
        return;
    }
    // drawn at the scale in both directions, in whole pixels (the last
    // row or column may be partly outside the picture, 30 at 1.25 is
    // 37.5): the buffer shows exactly the part drawn on (the source box).
    // Stretched to whole pixels instead (38 / 30 up, 1.25 across) its
    // text was laid out wider than measured: the clock ended in "...".
    double sw = w * scale, sh = h * scale;
    int pw = std::max(1, static_cast<int>(std::ceil(sw)));
    int ph = std::max(1, static_cast<int>(std::ceil(sh)));
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pw, ph);
    if (cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(s);
        clear();
        return;
    }
    cairo_t *cr = cairo_create(s);
    cairo_scale(cr, scale, scale);
    cairo_save(cr);
    paint(cr);
    cairo_restore(cr);
    cutCorners(cr, w, h, m_corners, m_radius);
    cairo_destroy(cr);
    wlr_buffer *buf = bufferFromCairo(s);
    cairo_surface_destroy(s);
    wlr_scene_buffer_set_buffer(m_buffer, buf);
    wlr_fbox src = {0, 0, std::min<double>(sw, pw), std::min<double>(sh, ph)};
    wlr_scene_buffer_set_source_box(m_buffer, &src);
    wlr_scene_buffer_set_dest_size(m_buffer, w, h);
    wlr_buffer_drop(buf);
}

void SceneImage::clear() {
    wlr_scene_buffer_set_buffer(m_buffer, nullptr);
    m_w = m_h = 0;
}

void SceneImage::setPosition(int x, int y) { wlr_scene_node_set_position(&m_buffer->node, x, y); }
void SceneImage::setEnabled(bool on) { wlr_scene_node_set_enabled(&m_buffer->node, on); }
void SceneImage::setOpacity(float a) { wlr_scene_buffer_set_opacity(m_buffer, a); }

} // namespace fbwl
