// SceneImage.cc - a scene graph node showing a cairo drawn image.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "SceneImage.hh"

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

SceneImage::SceneImage(wlr_scene_tree *parent) {
    m_buffer = wlr_scene_buffer_create(parent, nullptr);
}

SceneImage::~SceneImage() {
    if (m_buffer)
        wlr_scene_node_destroy(&m_buffer->node);
}

wlr_scene_node *SceneImage::node() { return &m_buffer->node; }

void SceneImage::draw(int w, int h, double scale, const std::function<void(cairo_t *)> &paint) {
    m_w = w;
    m_h = h;
    if (w <= 0 || h <= 0) {
        clear();
        return;
    }
    int pw = std::max(1, static_cast<int>(std::ceil(w * scale)));
    int ph = std::max(1, static_cast<int>(std::ceil(h * scale)));
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pw, ph);
    if (cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(s);
        clear();
        return;
    }
    cairo_t *cr = cairo_create(s);
    cairo_scale(cr, double(pw) / w, double(ph) / h);
    paint(cr);
    cairo_destroy(cr);
    wlr_buffer *buf = bufferFromCairo(s);
    cairo_surface_destroy(s);
    wlr_scene_buffer_set_buffer(m_buffer, buf);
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
