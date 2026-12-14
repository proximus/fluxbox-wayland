// SceneImage.hh - a scene graph node showing a cairo drawn image.
//
// Decorations, menus, the toolbar and the background are drawn with cairo
// into an image surface which is then handed to the wlroots scene graph as
// a wlr_buffer. The buffer is rendered at the output scale and shown with
// a logical destination size.
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "wlr.hh"

#include <cairo.h>
#include <functional>

namespace fbwl {

// Creates a wlr_buffer that owns (references) the cairo image surface.
wlr_buffer *bufferFromCairo(cairo_surface_t *surface);

class SceneImage {
public:
    explicit SceneImage(wlr_scene_tree *parent);
    ~SceneImage();
    SceneImage(const SceneImage &) = delete;
    SceneImage &operator=(const SceneImage &) = delete;

    // Draw a new image of logical size w x h at device scale `scale`.
    // `paint` is called with a cairo context in logical coordinates.
    void draw(int w, int h, double scale, const std::function<void(cairo_t *)> &paint);
    void clear();
    void setPosition(int x, int y);
    void setEnabled(bool on);
    void setOpacity(float a);
    wlr_scene_node *node();
    int width() const { return m_w; }
    int height() const { return m_h; }

private:
    wlr_scene_buffer *m_buffer = nullptr;
    int m_w = 0, m_h = 0;
};

} // namespace fbwl
