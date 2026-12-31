// SceneImage.hh - a scene graph node showing a cairo drawn image.
//
// Decorations, menus, the toolbar and the background are drawn with cairo
// into an image surface which is then handed to the wlroots scene graph as
// a wlr_buffer. The buffer is rendered at the output scale and shown with
// a logical destination size. Its corners can be round (fluxbox'
// roundCorners): cut out of the picture, and a click there goes to what is
// under it, like through fluxbox' X11 shape.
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
    // its round corners (Corner bits), from the next draw; their radius
    // (0: the one for its own size, cornerRadius)
    void setCorners(unsigned corners, double radius = 0) {
        m_corners = corners;
        m_radius = radius;
    }
    unsigned corners() const { return m_corners; }
    wlr_scene_node *node();
    int width() const { return m_w; }
    int height() const { return m_h; }

private:
    // on the buffer node: how its input test finds the image, and the node
    // destroyed with its parent (the image then has none)
    struct Addon {
        wlr_addon addon;
        SceneImage *image;
    };
    static void addonDestroy(wlr_addon *a);
    static bool acceptsInput(wlr_scene_buffer *b, double *sx, double *sy);
    static const wlr_addon_interface s_addonImpl;

    wlr_scene_buffer *m_buffer = nullptr;
    Addon m_addon{};
    int m_w = 0, m_h = 0;
    unsigned m_corners = 0;
    double m_radius = 0;
    double radius() const;
};

} // namespace fbwl
