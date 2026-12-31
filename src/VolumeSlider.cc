// VolumeSlider.cc - the volume tool's slider.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "VolumeSlider.hh"

#include "Audio.hh"
#include "Output.hh"
#include "SceneImage.hh"
#include "Server.hh"

#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace fbwl {

VolumeSlider::VolumeSlider(Server &s) : m_server(s) {
    m_tree = wlr_scene_tree_create(s.menuTree);
    m_image = std::make_unique<SceneImage>(m_tree);
    wlr_scene_node_set_enabled(&m_tree->node, false);
}

VolumeSlider::~VolumeSlider() {
    m_image.reset();
    wlr_scene_node_destroy(&m_tree->node);
}

VolumeSlider::Layout VolumeSlider::layout() const {
    const MenuTheme &t = m_server.theme.menu;
    const TextStyle &ts = t.frameText;
    Layout l;
    int bw = t.borderWidth;
    l.pad = t.bevelWidth + 4;
    l.fh = ts.font.height();
    l.icon = l.fh + l.fh / 2;
    l.knobH = std::max(6, l.fh / 2);
    l.knobW = l.fh + l.fh / 2;
    l.barW = std::max(4, l.fh / 4);
    l.barLen = l.fh * 8;
    l.inner = std::max({ts.font.textWidth("100%"), l.knobW, l.icon}) + l.pad;
    int h = 4 * l.pad + l.fh + l.knobH + l.barLen + l.icon;
    l.W = l.inner + 2 * l.pad + 2 * bw;
    l.H = h + 2 * bw;
    l.barTop = bw + 2 * l.pad + l.fh + l.knobH / 2;
    l.barBottom = l.barTop + l.barLen;
    l.iconTop = l.barBottom + l.knobH - l.knobH / 2 + l.pad;
    return l;
}

int VolumeSlider::level() const {
    if (m_asked >= 0)
        return m_asked;
    const auto &o = m_server.audio ? m_server.audio->output() : std::nullopt;
    return o ? std::clamp(o->percent, 0, 100) : 0;
}

bool VolumeSlider::muted() const {
    const auto &o = m_server.audio ? m_server.audio->output() : std::nullopt;
    return o && o->muted;
}

void VolumeSlider::show(const wlr_box &tool, int x, int y, bool beside) {
    if (!m_server.audio)
        return;
    m_server.audio->follow();
    m_tool = tool;
    m_asked = -1;
    m_dragging = false;
    Layout l = layout();
    Output *o = m_server.outputAt(tool.x + tool.width / 2.0, tool.y + tool.height / 2.0);
    if (!o)
        o = m_server.primaryOutput();
    if (!o)
        return;
    const wlr_box &b = o->box;
    if (beside) {
        // a vertical toolbar: next to it, towards the middle of the monitor
        bool right = tool.x + tool.width / 2 < b.x + b.width / 2;
        m_x = right ? tool.x + tool.width : tool.x - l.W;
        m_y = y - l.H / 2;
    } else {
        bool above = tool.y + tool.height / 2 >= b.y + b.height / 2;
        m_x = x - l.W / 2;
        m_y = above ? tool.y - l.H : tool.y + tool.height;
    }
    m_x = std::clamp(m_x, b.x, std::max(b.x, b.x + b.width - l.W));
    m_y = std::clamp(m_y, b.y, std::max(b.y, b.y + b.height - l.H));
    m_visible = true;
    m_drawPending = false;
    draw(); // at once: shown, it is not empty or an old picture for a frame
    wlr_scene_node_set_position(&m_tree->node, m_x, m_y);
    wlr_scene_node_raise_to_top(&m_tree->node);
    wlr_scene_node_set_enabled(&m_tree->node, true);
}

void VolumeSlider::hide() {
    if (!m_visible)
        return;
    m_visible = false;
    m_dragging = false;
    m_asked = -1;
    wlr_scene_node_set_enabled(&m_tree->node, false);
}

bool VolumeSlider::contains(double lx, double ly) const {
    Layout l = layout();
    return m_visible && lx >= m_x && lx < m_x + l.W && ly >= m_y && ly < m_y + l.H;
}

bool VolumeSlider::onTool(double lx, double ly) const {
    return m_visible && lx >= m_tool.x && lx < m_tool.x + m_tool.width && ly >= m_tool.y &&
           ly < m_tool.y + m_tool.height;
}

int VolumeSlider::levelAt(double ly) const {
    Layout l = layout();
    double f = (m_y + l.barBottom - ly) / l.barLen;
    return std::clamp(static_cast<int>(std::lround(f * 100)), 0, 100);
}

void VolumeSlider::set(int percent) {
    percent = std::clamp(percent, 0, 100);
    if (percent == level())
        return;
    m_asked = percent;
    m_server.audio->setVolume(percent);
    render();
}

void VolumeSlider::press(double lx, double ly) {
    (void)lx;
    Layout l = layout();
    if (ly >= m_y + l.iconTop - l.pad / 2) {
        m_server.audio->toggleMute(false); // the speaker
        return;
    }
    m_dragging = true;
    set(levelAt(ly));
}

void VolumeSlider::motion(double ly) {
    if (m_dragging)
        set(levelAt(ly));
}

void VolumeSlider::release() {
    m_dragging = false;
    update(); // the level read meanwhile
}

void VolumeSlider::scroll(int steps) {
    set(level() - steps * 5);
}

bool VolumeSlider::handleKey(uint32_t sym) {
    switch (sym) {
    case XKB_KEY_Up:
    case XKB_KEY_Right: set(level() + 5); return true;
    case XKB_KEY_Down:
    case XKB_KEY_Left: set(level() - 5); return true;
    case XKB_KEY_Page_Up: set(level() + 10); return true;
    case XKB_KEY_Page_Down: set(level() - 10); return true;
    case XKB_KEY_Home: set(100); return true;
    case XKB_KEY_End: set(0); return true;
    case XKB_KEY_m:
    case XKB_KEY_M: m_server.audio->toggleMute(false); return true;
    case XKB_KEY_Escape:
    case XKB_KEY_Return:
    case XKB_KEY_KP_Enter: m_server.hideMenus(); return true;
    default: return false;
    }
}

void VolumeSlider::update() {
    if (!m_visible)
        return;
    // the level asked for until it is read back, not one read in between
    if (!m_dragging && m_server.audio && !m_server.audio->changing())
        m_asked = -1;
    render();
}

void VolumeSlider::render() {
    if (!m_visible || m_drawPending)
        return;
    m_drawPending = true;
    for (Output *o : m_server.outputs)
        wlr_output_schedule_frame(o->wlr);
}

void VolumeSlider::drawPending() {
    if (!m_drawPending)
        return;
    m_drawPending = false;
    draw();
}

void VolumeSlider::draw() {
    if (!m_visible)
        return;
    ++m_draws;
    const MenuTheme &t = m_server.theme.menu;
    const TextStyle &ts = t.frameText;
    Layout l = layout();
    int bw = t.borderWidth;
    int lev = level();
    bool mute = muted();
    std::string text = std::to_string(lev) + "%";
    double scale = m_server.renderScale;
    const double fg[3] = {ts.color.rf(), ts.color.gf(), ts.color.bf()};
    std::string name = volumeIconName(AudioLevel{lev, mute});
    int px = std::max(1, static_cast<int>(std::lround(l.icon * scale)));
    char key[96];
    snprintf(key, sizeof key, "%s@%d@%.3f,%.3f,%.3f", name.c_str(), px, fg[0], fg[1], fg[2]);
    if (m_iconKey != key) {
        m_iconKey = key;
        m_icon = loadThemedIcon(name, px, m_server.iconTheme(), {}, fg);
    }
    m_image->draw(l.W, l.H, scale, [&](cairo_t *cr) {
        cairo_set_source_rgb(cr, t.borderColor.rf(), t.borderColor.gf(), t.borderColor.bf());
        cairo_paint(cr);
        t.frame.render(cr, bw, bw, l.W - 2 * bw, l.H - 2 * bw, scale);
        int cx = l.W / 2;
        ts.font.draw(cr, text, cx - ts.font.textWidth(text) / 2, bw + l.pad, ts.color);
        // the bar: its track in the text colour, faint; up to the knob in
        // the highlight (faint too while muted)
        int knobY = l.barBottom - l.barLen * lev / 100;
        double bx = cx - l.barW / 2.0;
        cairo_set_source_rgba(cr, fg[0], fg[1], fg[2], 0.25);
        cairo_rectangle(cr, bx, l.barTop, l.barW, l.barLen);
        cairo_fill(cr);
        if (lev > 0) {
            if (mute) {
                cairo_set_source_rgba(cr, fg[0], fg[1], fg[2], 0.45);
                cairo_rectangle(cr, bx, knobY, l.barW, l.barBottom - knobY);
                cairo_fill(cr);
            } else {
                t.hilite.render(cr, static_cast<int>(bx), knobY, l.barW, l.barBottom - knobY, scale);
            }
        }
        // the knob
        int kx = cx - l.knobW / 2, ky = knobY - l.knobH / 2;
        t.hilite.render(cr, kx, ky, l.knobW, l.knobH, scale);
        cairo_set_source_rgb(cr, fg[0], fg[1], fg[2]);
        cairo_set_line_width(cr, 1);
        cairo_rectangle(cr, kx + 0.5, ky + 0.5, l.knobW - 1, l.knobH - 1);
        cairo_stroke(cr);
        // the speaker: mutes
        if (cairo_surface_t *ic = m_icon.get()) {
            double iw = cairo_image_surface_get_width(ic), ih = cairo_image_surface_get_height(ic);
            double f = std::min(l.icon / iw, l.icon / ih);
            cairo_save(cr);
            cairo_translate(cr, cx - iw * f / 2, l.iconTop + (l.icon - ih * f) / 2);
            cairo_scale(cr, f, f);
            cairo_set_source_surface(cr, ic, 0, 0);
            cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
            cairo_paint(cr);
            cairo_restore(cr);
        }
    });
}

std::string VolumeSlider::describe() const {
    if (!m_visible)
        return "shown=0\n";
    Layout l = layout();
    char b[256];
    snprintf(b, sizeof b, "shown=1\tlevel=%d\tmuted=%d\tgeom=%d,%d,%dx%d\tbar=%d,%d,%d\tspeaker=%d,%d\tdraws=%llu\n",
             level(), muted() ? 1 : 0, m_x, m_y, l.W, l.H, m_x + l.W / 2, m_y + l.barTop, m_y + l.barBottom,
             m_x + l.W / 2, m_y + l.iconTop + l.icon / 2, static_cast<unsigned long long>(m_draws));
    return b;
}

} // namespace fbwl
