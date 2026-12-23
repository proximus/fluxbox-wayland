// Tooltip.cc - the whole title of a cut off iconbar button or tab.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Tooltip.hh"

#include "Output.hh"
#include "SceneImage.hh"
#include "Server.hh"

#include <algorithm>
#include <cmath>

namespace fbwl {

Tooltip::Tooltip(Server &s) : m_server(s) {
    m_tree = wlr_scene_tree_create(s.osdTree);
    m_image = std::make_unique<SceneImage>(m_tree);
    wlr_scene_node_set_enabled(&m_tree->node, false);
    m_timer = wl_event_loop_add_timer(s.loop, [](void *d) {
        static_cast<Tooltip *>(d)->show();
        return 0;
    }, this);
    reconfigure();
}

Tooltip::~Tooltip() {
    if (m_timer)
        wl_event_source_remove(m_timer);
    m_image.reset();
    wlr_scene_node_destroy(&m_tree->node);
}

void Tooltip::reconfigure() {
    m_delay = m_server.config.scrInt("tooltipDelay", 500);
    if (m_delay < 0)
        hide();
}

void Tooltip::hover(const void *key, int kind, const std::string &text) {
    bool same = key == m_key && kind == m_kind;
    if (same && text == m_text)
        return;
    // something else: anew; the same with a new title: that after the delay,
    // unless it was clicked (a click may change its title: minimized)
    hide();
    if (!same)
        m_clicked = false;
    m_key = key;
    m_kind = kind;
    m_text = text;
    if (key && !m_clicked && m_delay >= 0)
        wl_event_source_timer_update(m_timer, std::max(1, m_delay)); // 0 would disarm it
}

void Tooltip::click() {
    hide();
    m_clicked = true;
}

void Tooltip::hide() {
    wl_event_source_timer_update(m_timer, 0);
    if (m_shown) {
        m_shown = false;
        wlr_scene_node_set_enabled(&m_tree->node, false);
    }
}

void Tooltip::show() {
    if (!m_key || m_clicked || m_delay < 0 || m_text.empty())
        return;
    const MenuTheme &t = m_server.theme.menu;
    const TextStyle &ts = t.frameText;
    int bw = t.borderWidth, pad = t.bevelWidth + 2;
    m_w = ts.font.textWidth(m_text) + 2 * pad;
    m_h = ts.font.height() + 2 * pad;
    int W = m_w + 2 * bw, H = m_h + 2 * bw;
    // below the pointer (above it when that does not fit), on its monitor
    double cx = m_server.cursor->x, cy = m_server.cursor->y;
    int x = static_cast<int>(std::lround(cx)) - W / 2, y = static_cast<int>(std::lround(cy)) + 20;
    if (Output *o = m_server.outputAt(cx, cy)) {
        const wlr_box &b = o->box;
        if (y + H > b.y + b.height)
            y = static_cast<int>(std::lround(cy)) - 10 - H;
        x = std::clamp(x, b.x, std::max(b.x, b.x + b.width - W));
        y = std::clamp(y, b.y, std::max(b.y, b.y + b.height - H));
    }
    m_x = x;
    m_y = y;
    double scale = m_server.renderScale;
    m_image->draw(W, H, scale, [&](cairo_t *cr) {
        cairo_set_source_rgb(cr, t.borderColor.rf(), t.borderColor.gf(), t.borderColor.bf());
        cairo_paint(cr);
        t.frame.render(cr, bw, bw, m_w, m_h, scale);
        ts.font.draw(cr, m_text, bw + pad, bw + pad, ts.color);
    });
    wlr_scene_node_set_position(&m_tree->node, m_x, m_y);
    wlr_scene_node_raise_to_top(&m_tree->node);
    wlr_scene_node_set_enabled(&m_tree->node, true);
    m_shown = true;
}

std::string Tooltip::describe() const {
    if (!m_shown)
        return std::string("shown=0\tpending=") + (m_key && !m_clicked && m_delay >= 0 ? "1" : "0") + "\n";
    return "shown=1\ttext=" + m_text + "\tx=" + std::to_string(m_x) + "\ty=" + std::to_string(m_y) +
           "\tw=" + std::to_string(m_w + 2 * m_server.theme.menu.borderWidth) + "\n";
}

} // namespace fbwl
