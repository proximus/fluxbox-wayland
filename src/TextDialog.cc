// TextDialog.cc - fluxbox' text input dialogs.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "TextDialog.hh"
#include "Background.hh"
#include "Commands.hh"
#include "Output.hh"
#include "StringUtil.hh"
#include "Window.hh"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <xkbcommon/xkbcommon-compose.h>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace fbwl {

namespace {
const unsigned kShift = WLR_MODIFIER_SHIFT, kCtrl = WLR_MODIFIER_CTRL, kAlt = WLR_MODIFIER_ALT;
} // namespace

TextDialog::TextDialog(Server &s, Options o) : m_server(s), m_opt(std::move(o)) {
    tag = {NodeTag::Osd, this};
    m_tree = wlr_scene_tree_create(s.osdTree);
    m_tree->node.data = &tag;
    m_image = std::make_unique<SceneImage>(m_tree);
    m_image->node()->data = &tag;
    m_edit.setText(m_opt.text);
    if (!m_opt.historyFile.empty()) {
        bool ok = false;
        std::string text = readFile(expandPath(m_opt.historyFile), &ok);
        std::vector<std::string> h;
        for (const auto &line : split(text, '\n'))
            if (!trim(line).empty())
                h.push_back(line);
        m_edit.setHistory(h);
    }
    if (xkb_compose_table *table = s.composeTable())
        m_compose = xkb_compose_state_new(table, XKB_COMPOSE_STATE_NO_FLAGS);
    m_repeat = wl_event_loop_add_timer(s.loop, [](void *d) -> int {
        auto *t = static_cast<TextDialog *>(d);
        if (!t->m_repeatKey)
            return 0;
        wlr_keyboard *kb = wlr_seat_get_keyboard(t->m_server.seat);
        int rate = kb ? kb->repeat_info.rate : 25;
        if (rate > 0)
            wl_event_source_timer_update(t->m_repeat, std::max(1, 1000 / rate));
        t->handle(t->m_repeatSym, t->m_repeatMods, t->m_repeatText);
        return 0;
    }, this);
    place();
    render();
}

TextDialog::~TextDialog() {
    if (m_repeat)
        wl_event_source_remove(m_repeat);
    if (m_compose)
        xkb_compose_state_unref(m_compose);
    m_image.reset();
    wlr_scene_node_destroy(&m_tree->node);
}

void TextDialog::place() {
    const MenuTheme &t = m_server.theme.menu;
    Output *o = m_server.cursorOutput();
    wlr_box ob = o ? o->box : wlr_box{0, 0, 1280, 720};
    int fh = t.frameText.font.height();
    int th = t.effectiveTitleHeight();
    m_w = std::clamp(ob.width / 3, 360, 900);
    m_h = th + fh + 4 * t.bevelWidth + 8 + t.borderWidth;
    // like fbrun: centred, a little above the middle
    m_x = ob.x + (ob.width - m_w) / 2;
    m_y = ob.y + (ob.height - m_h) / 3;
    wlr_scene_node_set_position(&m_tree->node, m_x, m_y);
}

bool TextDialog::contains(double lx, double ly) const {
    int bw = m_server.theme.menu.borderWidth;
    return lx >= m_x && lx < m_x + m_w + 2 * bw && ly >= m_y && ly < m_y + m_h + 2 * bw;
}

bool TextDialog::onTitle(double lx, double ly) const {
    int bw = m_server.theme.menu.borderWidth;
    return contains(lx, ly) && ly < m_y + bw + m_server.theme.menu.effectiveTitleHeight();
}

void TextDialog::startMove(double lx, double ly) {
    m_moving = true;
    m_moveDX = lx - m_x;
    m_moveDY = ly - m_y;
}

void TextDialog::moveTo(double lx, double ly) {
    int nx = static_cast<int>(std::lround(lx - m_moveDX)), ny = static_cast<int>(std::lround(ly - m_moveDY));
    // keep its title on the screen so it can be dragged back
    wlr_box lb;
    wlr_output_layout_get_box(m_server.outputLayout, nullptr, &lb);
    if (lb.width > 0 && lb.height > 0) {
        int th = m_server.theme.menu.effectiveTitleHeight();
        nx = std::clamp(nx, lb.x - m_w + 40, lb.x + lb.width - 40);
        ny = std::clamp(ny, lb.y, lb.y + lb.height - th);
    }
    m_x = nx;
    m_y = ny;
    wlr_scene_node_set_position(&m_tree->node, m_x, m_y);
}

void TextDialog::render() {
    const MenuTheme &t = m_server.theme.menu;
    int bw = t.borderWidth;
    int W = m_w + 2 * bw, H = m_h + 2 * bw;
    int th = t.effectiveTitleHeight();
    double scale = m_server.renderScale;
    m_image->draw(W, H, scale, [&](cairo_t *cr) {
        cairo_set_source_rgb(cr, t.borderColor.rf(), t.borderColor.gf(), t.borderColor.bf());
        cairo_paint(cr);
        // the title, like a menu's
        t.title.render(cr, bw, bw, m_w, th, scale);
        t.titleText.font.drawInBox(cr, m_opt.title, bw, bw, m_w, th, t.titleText.justify, t.titleText.color,
                                   t.bevelWidth + 2);
        // the line, in the menu frame's look; the text scrolled so the
        // cursor stays visible
        int ey = bw + th + bw;
        int eh = H - ey - bw;
        t.frame.render(cr, bw, ey, m_w, eh, scale);
        const Font &f = t.frameText.font;
        const Color &c = t.frameText.color;
        int pad = t.bevelWidth + 6;
        int boxW = m_w - 2 * pad;
        const std::string &text = m_edit.text();
        double ty = ey + (eh - f.height()) / 2.0;
        // the prompt stays at the left; the text after it scrolls
        int promptW = m_opt.prompt.empty() ? 0 : f.textWidth(m_opt.prompt);
        if (promptW > 0) {
            cairo_save(cr);
            cairo_rectangle(cr, bw + pad, ey, boxW, eh);
            cairo_clip(cr);
            f.draw(cr, m_opt.prompt, bw + pad, ty, c);
            cairo_restore(cr);
        }
        int tx = bw + pad + promptW, tw = std::max(1, boxW - promptW);
        int curX = f.textWidth(text.substr(0, m_edit.cursor()));
        int shift = std::max(0, curX - tw + 2);
        cairo_save(cr);
        cairo_rectangle(cr, tx, ey, tw, eh);
        cairo_clip(cr);
        if (text.empty() && !m_opt.hint.empty()) {
            // the hint, faint, until something is typed
            cairo_push_group(cr);
            f.draw(cr, m_opt.hint, tx + 2, ty, c);
            cairo_pop_group_to_source(cr);
            cairo_paint_with_alpha(cr, 0.45);
        }
        f.draw(cr, text, tx - shift, ty, c);
        // the cursor
        double cx = std::floor(tx - shift + curX) + 0.5;
        cairo_set_source_rgb(cr, c.rf(), c.gf(), c.bf());
        cairo_set_line_width(cr, 1.0);
        cairo_move_to(cr, cx, ty);
        cairo_line_to(cr, cx, ty + f.height());
        cairo_stroke(cr);
        cairo_restore(cr);
    });
    int alpha = m_server.config.scrInt("menu.alpha", 255);
    m_image->setOpacity(std::clamp(alpha, 0, 255) / 255.0f);
}

void TextDialog::keyPressed(uint32_t keycode, uint32_t sym, unsigned mods, const std::string &utf8) {
    // repeat everything but Enter, Escape and Tab while it is held
    bool repeats = sym != XKB_KEY_Return && sym != XKB_KEY_KP_Enter && sym != XKB_KEY_Escape && sym != XKB_KEY_Tab &&
                   !(sym >= XKB_KEY_Shift_L && sym <= XKB_KEY_Hyper_R);
    m_repeatKey = 0;
    wl_event_source_timer_update(m_repeat, 0);
    if (repeats) {
        wlr_keyboard *kb = wlr_seat_get_keyboard(m_server.seat);
        int rate = kb ? kb->repeat_info.rate : 25, delay = kb ? kb->repeat_info.delay : 600;
        if (rate > 0) {
            m_repeatKey = keycode;
            m_repeatSym = sym;
            m_repeatMods = mods;
            m_repeatText = utf8;
            wl_event_source_timer_update(m_repeat, std::max(1, delay));
        }
    }
    handle(sym, mods, utf8); // may close (and delete) the dialog: last
}

bool TextDialog::compose(uint32_t &sym, std::string &utf8) {
    if (!m_compose || xkb_compose_state_feed(m_compose, sym) != XKB_COMPOSE_FEED_ACCEPTED)
        return true; // no table, or a modifier: as it is
    switch (xkb_compose_state_get_status(m_compose)) {
    case XKB_COMPOSE_COMPOSING:
        return false; // e.g. the dead tilde, waiting for the next key
    case XKB_COMPOSE_COMPOSED: {
        char buf[64] = {};
        int n = xkb_compose_state_get_utf8(m_compose, buf, sizeof buf);
        utf8 = n > 0 ? std::string(buf, std::min<int>(n, sizeof buf - 1)) : std::string();
        sym = xkb_compose_state_get_one_sym(m_compose);
        xkb_compose_state_reset(m_compose);
        return true;
    }
    case XKB_COMPOSE_CANCELLED:
        xkb_compose_state_reset(m_compose);
        return false; // a sequence that leads nowhere types nothing, as in GTK
    case XKB_COMPOSE_NOTHING:
        break;
    }
    return true;
}

void TextDialog::keyReleased(uint32_t keycode) {
    if (keycode == m_repeatKey) {
        m_repeatKey = 0;
        wl_event_source_timer_update(m_repeat, 0);
    }
}

void TextDialog::handle(uint32_t sym, unsigned mods, const std::string &utf8) {
    bool ctrl = mods & kCtrl;
    switch (sym) {
    case XKB_KEY_Return:
    case XKB_KEY_KP_Enter:
        finish(true);
        return;
    case XKB_KEY_Escape:
        finish(false);
        return;
    case XKB_KEY_BackSpace: ctrl ? m_edit.killWord() : m_edit.backspace(); break;
    case XKB_KEY_Delete:
    case XKB_KEY_KP_Delete: m_edit.del(); break;
    case XKB_KEY_Left:
    case XKB_KEY_KP_Left: ctrl ? m_edit.wordLeft() : m_edit.left(); break;
    case XKB_KEY_Right:
    case XKB_KEY_KP_Right: ctrl ? m_edit.wordRight() : m_edit.right(); break;
    case XKB_KEY_Home:
    case XKB_KEY_KP_Home: m_edit.home(); break;
    case XKB_KEY_End:
    case XKB_KEY_KP_End: m_edit.end(); break;
    case XKB_KEY_Up:
    case XKB_KEY_KP_Up: m_edit.up(); break;
    case XKB_KEY_Down:
    case XKB_KEY_KP_Down: m_edit.down(); break;
    case XKB_KEY_Tab:
    case XKB_KEY_ISO_Left_Tab:
        if (m_opt.completer)
            m_edit.complete(m_opt.completer);
        break;
    default:
        if (ctrl && !(mods & kAlt)) {
            // the usual line editing keys of a shell
            switch (xkb_keysym_to_lower(sym)) {
            case XKB_KEY_a: m_edit.home(); break;
            case XKB_KEY_e: m_edit.end(); break;
            case XKB_KEY_k: m_edit.killToEnd(); break;
            case XKB_KEY_u: m_edit.killToStart(); break;
            case XKB_KEY_w: m_edit.killWord(); break;
            case XKB_KEY_c: finish(false); return;
            default: break;
            }
        } else if (!utf8.empty()) {
            m_edit.insert(utf8);
        }
        break;
    }
    (void)kShift;
    render();
}

void TextDialog::saveHistory(const std::string &line) {
    if (m_opt.historyFile.empty() || trim(line).empty())
        return;
    std::string path = expandPath(m_opt.historyFile);
    bool ok = false;
    std::vector<std::string> h;
    for (const auto &l : split(readFile(path, &ok), '\n'))
        if (!trim(l).empty() && l != line) // the line once, as the newest
            h.push_back(l);
    h.push_back(line);
    if (h.size() > m_opt.historySize)
        h.erase(h.begin(), h.end() - static_cast<long>(m_opt.historySize));
    std::ofstream f(path);
    for (const auto &l : h)
        f << l << "\n";
}

void TextDialog::stop() {
    m_repeatKey = 0;
    wl_event_source_timer_update(m_repeat, 0);
    wlr_scene_node_set_enabled(&m_tree->node, false);
}

void TextDialog::finish(bool accepted) {
    std::string line = m_edit.text();
    auto accept = m_opt.accept;
    if (accepted)
        saveHistory(line);
    m_server.closeDialog(); // deletes this later; nothing of it is used below
    if (accepted && accept)
        accept(line);
}

void showDialog(Server &s, TextDialog::Options o) {
    s.hideMenus();
    s.closeDialog();
    s.dialog = std::make_unique<TextDialog>(s, std::move(o));
}

void openRunDialog(Server &s) {
    TextDialog::Options o;
    o.title = "Run";
    o.prompt = "$ ";
    o.hint = "program or command line, Tab completes";
    // fbrun's own history file, shared with X11 fluxbox
    o.historyFile = s.fluxboxDir() + "/fbrun_history";
    o.completer = [](const std::string &word, bool first) {
        const char *p = getenv("PATH");
        return runCompletions(word, first, p ? p : "/usr/local/bin:/usr/bin:/bin");
    };
    o.accept = [&s](const std::string &line) {
        if (trim(line).empty())
            return;
        wlr_log(WLR_INFO, "run: %s", line.c_str());
        // like Exec: fbsetbg and feh lines set the wallpaper
        if (s.background && s.background->handleCommand(line))
            return;
        s.spawn(line);
    };
    showDialog(s, std::move(o));
}

void openCommandDialog(Server &s) {
    TextDialog::Options o;
    o.title = "Command";
    o.prompt = ": ";
    o.hint = "fluxbox command, e.g. Workspace 2 (Tab completes)";
    o.completer = [](const std::string &word, bool first) {
        std::vector<std::string> out;
        if (!first)
            return out;
        std::string w = toLower(word);
        for (const auto &n : commandNames())
            if (n.compare(0, w.size(), w) == 0)
                out.push_back(n);
        return out;
    };
    o.accept = [&s](const std::string &line) {
        if (trim(line).empty())
            return;
        if (!s.executeCommand(line))
            wlr_log(WLR_ERROR, "CommandDialog: unknown command '%s'", line.c_str());
    };
    showDialog(s, std::move(o));
}

void openSetTitleDialog(Server &s, Window *w) {
    if (!w)
        return;
    TextDialog::Options o;
    o.title = "Set Title";
    o.text = w->title();
    o.hint = "empty: the window's own title";
    o.accept = [&s, w](const std::string &line) {
        if (std::find(s.windows.begin(), s.windows.end(), w) == s.windows.end())
            return; // closed meanwhile
        // empty: the window's own title again
        w->titleOverride = trim(line);
        w->redraw();
        s.notifyWindowChanged(w);
    };
    showDialog(s, std::move(o));
}

void openWorkspaceNameDialog(Server &s) {
    TextDialog::Options o;
    int ws = s.currentWorkspace;
    o.title = "Workspace Name";
    o.text = s.workspaceName(ws);
    o.hint = "the name of this workspace";
    o.accept = [&s, ws](const std::string &line) {
        if (trim(line).empty() || ws >= s.workspaceCount)
            return;
        s.setWorkspaceName(ws, trim(line));
        s.saveRC();
    };
    showDialog(s, std::move(o));
}

void openClockFormatDialog(Server &s) {
    TextDialog::Options o;
    o.title = "Edit Clock Format";
    o.text = s.config.scr("strftimeFormat", "%k:%M");
    o.hint = "strftime format, e.g. %a %H:%M";
    o.accept = [&s](const std::string &line) {
        std::string f = trim(line);
        if (f.empty())
            return;
        s.config.setScr("strftimeFormat", f);
        s.saveRC();
        s.reconfigure();
    };
    showDialog(s, std::move(o));
}

void openResourceDialog(Server &s) {
    TextDialog::Options o;
    o.title = "Set Resource Value";
    o.hint = "name value, e.g. session.screen0.toolbar.visible false";
    o.accept = [&s](const std::string &line) {
        std::string l = trim(line);
        size_t sp = l.find_first_of(" \t");
        if (sp == std::string::npos) {
            wlr_log(WLR_ERROR, "SetResourceValueDialog: \"%s\" is not \"name value\"", l.c_str());
            return;
        }
        std::string name = l.substr(0, sp), value = trim(l.substr(sp));
        if (name.back() == ':')
            name.pop_back(); // "name: value" as in the init file
        s.config.set(name, value);
        s.saveRC();
        s.reconfigure();
    };
    showDialog(s, std::move(o));
}

} // namespace fbwl
