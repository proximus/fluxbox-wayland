// LevelOsd.cc - the on-screen level of the volume and brightness keys.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "LevelOsd.hh"

#include "Output.hh"
#include "SceneImage.hh"
#include "Server.hh"

#include <algorithm>
#include <cmath>

namespace fbwl {

namespace {
constexpr int kShownMs = 1500;
}

LevelOsd::LevelOsd(Server &s) : m_server(s) {
    m_tree = wlr_scene_tree_create(s.osdTree);
    m_image = std::make_unique<SceneImage>(m_tree);
    wlr_scene_node_set_enabled(&m_tree->node, false);
    m_timer = wl_event_loop_add_timer(s.loop, [](void *d) {
        static_cast<LevelOsd *>(d)->hide();
        return 0;
    }, this);
}

LevelOsd::~LevelOsd() {
    if (m_timer)
        wl_event_source_remove(m_timer);
    m_image.reset();
    wlr_scene_node_destroy(&m_tree->node);
}

void LevelOsd::show(const std::string &label, int percent, bool muted) {
    m_label = muted ? label + " (muted)" : label + " " + std::to_string(std::clamp(percent, 0, 100)) + "%";
    m_percent = std::clamp(percent, 0, 100);
    m_muted = muted;
    const MenuTheme &t = m_server.theme.menu;
    const TextStyle &ts = t.frameText;
    int bw = t.borderWidth, pad = t.bevelWidth + 4;
    int fh = ts.font.height();
    int barH = std::max(4, fh / 2);
    int inner = std::max(ts.font.textWidth(m_label), fh * 12);
    int w = inner + 2 * pad, h = fh + barH + 3 * pad;
    int W = w + 2 * bw, H = h + 2 * bw;
    Output *o = m_server.cursorOutput();
    if (!o)
        o = m_server.primaryOutput();
    if (!o)
        return;
    const wlr_box &b = o->box;
    int x = b.x + (b.width - W) / 2, y = b.y + b.height * 4 / 5 - H / 2;
    double scale = m_server.renderScale;
    m_image->draw(W, H, scale, [&](cairo_t *cr) {
        cairo_set_source_rgb(cr, t.borderColor.rf(), t.borderColor.gf(), t.borderColor.bf());
        cairo_paint(cr);
        t.frame.render(cr, bw, bw, w, h, scale);
        int tx = bw + pad + (inner - ts.font.textWidth(m_label)) / 2;
        ts.font.draw(cr, m_label, tx, bw + pad, ts.color);
        // the bar: its track in the text colour, faint; the level in the
        // highlight colour
        double bx = bw + pad, by = bw + 2 * pad + fh;
        cairo_set_source_rgba(cr, ts.color.rf(), ts.color.gf(), ts.color.bf(), 0.25);
        cairo_rectangle(cr, bx, by, inner, barH);
        cairo_fill(cr);
        if (!muted && m_percent > 0)
            t.hilite.render(cr, static_cast<int>(bx), static_cast<int>(by), std::max(1, inner * m_percent / 100), barH,
                            scale);
    });
    wlr_scene_node_set_position(&m_tree->node, x, y);
    wlr_scene_node_raise_to_top(&m_tree->node);
    wlr_scene_node_set_enabled(&m_tree->node, true);
    m_shown = true;
    wl_event_source_timer_update(m_timer, kShownMs);
}

void LevelOsd::hide() {
    wl_event_source_timer_update(m_timer, 0);
    if (!m_shown)
        return;
    m_shown = false;
    wlr_scene_node_set_enabled(&m_tree->node, false);
}

std::string LevelOsd::describe() const {
    if (!m_shown)
        return "shown=0\n";
    return "shown=1\tlabel=" + m_label + "\tlevel=" + std::to_string(m_percent) + "\tmuted=" + (m_muted ? "1" : "0") +
           "\n";
}

} // namespace fbwl
