// Menu.cc - fluxbox menus: rendering and interaction.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Menu.hh"
#include "Corners.hh"
#include "Image.hh"
#include "Output.hh"
#include "Window.hh"

#include <algorithm>
#include <cmath>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace fbwl {

Menu::Menu(Server &s, std::string t) : server(s), title(std::move(t)) {
    tag = {NodeTag::Menu, this};
}

Menu::~Menu() {
    if (m_subTimer)
        wl_event_source_remove(m_subTimer);
    if (m_visible)
        hide();
    m_image.reset();
    if (m_tree)
        wlr_scene_node_destroy(&m_tree->node);
}

MenuItem &Menu::addCommand(const std::string &label, const std::string &cmd, const std::string &icon) {
    auto it = std::make_unique<MenuItem>();
    it->label = label;
    it->icon = icon;
    it->command = buildCommand(server, cmd);
    items.push_back(std::move(it));
    return *items.back();
}

MenuItem &Menu::addInt(const std::string &label, int min, int max, int step, std::function<int()> get,
                       std::function<void(Server &, int)> set) {
    auto it = std::make_unique<MenuItem>();
    it->intLabel = label;
    it->intMin = min;
    it->intMax = max;
    it->intStep = std::max(1, step);
    it->intGet = std::move(get);
    it->intSet = std::move(set);
    it->label = label + ": " + std::to_string(std::clamp(it->intGet(), min, max));
    it->closeOnActivate = false; // a click changes nothing: the menu stays
    items.push_back(std::move(it));
    return *items.back();
}

bool Menu::adjustInt(int index, int delta) {
    if (index < 0 || index >= static_cast<int>(items.size()) || !items[index]->intGet)
        return false;
    MenuItem &it = *items[index];
    int cur = std::clamp(it.intGet(), it.intMin, it.intMax);
    int v = std::clamp(cur + delta * it.intStep, it.intMin, it.intMax);
    if (v != cur && it.intSet)
        it.intSet(server, v); // may reconfigure: the menu stays (as for a toggle)
    it.label = it.intLabel + ": " + std::to_string(std::clamp(it.intGet(), it.intMin, it.intMax));
    if (m_visible) {
        // the label's width may change (9 -> 10); keep the place
        int ox = x, oy = y;
        layout();
        x = ox;
        y = oy;
        render();
    }
    return true;
}

bool Menu::scrollAt(double lx, double ly, int steps) {
    int idx = itemAt(lx, ly);
    if (idx < 0 || !items[idx]->intGet)
        return false;
    if (steps != 0)
        adjustInt(idx, -steps);
    return true;
}

bool Menu::clickInt(int index, int button, uint32_t timeMs) {
    if (index < 0 || index >= static_cast<int>(items.size()) || !items[index]->intGet)
        return false;
    // fast clicks: 5 steps at a time (fluxbox: within 200 ms)
    int n = m_intClicked && timeMs - m_lastIntClick <= 200 ? 5 : 1;
    m_intClicked = true;
    m_lastIntClick = timeMs;
    if (button == 1)
        adjustInt(index, -n);
    else if (button == 3)
        adjustInt(index, n);
    return true;
}

bool Menu::itemCenter(const std::string &prefix, int &cx, int &cy) const {
    for (size_t i = 0; i < items.size(); ++i)
        if (items[i]->label.rfind(prefix, 0) == 0) {
            int ix, iy;
            itemRect(static_cast<int>(i), ix, iy);
            cx = x + ix + m_colW / 2;
            cy = y + iy + m_itemH / 2;
            return true;
        }
    return false;
}

MenuItem &Menu::addAction(const std::string &label, std::function<void(Server &, CmdContext &)> fn) {
    auto it = std::make_unique<MenuItem>();
    it->label = label;
    it->action = std::move(fn);
    items.push_back(std::move(it));
    return *items.back();
}

MenuItem &Menu::addSubmenu(const std::string &label, std::unique_ptr<Menu> sub, const std::string &icon) {
    auto it = std::make_unique<MenuItem>();
    it->kind = MenuItem::Kind::Submenu;
    it->label = label;
    it->icon = icon;
    sub->parent = this;
    it->submenu = std::move(sub);
    items.push_back(std::move(it));
    return *items.back();
}

void Menu::addSeparator() {
    auto it = std::make_unique<MenuItem>();
    it->kind = MenuItem::Kind::Separator;
    it->enabled = false;
    items.push_back(std::move(it));
}

MenuItem &Menu::addNop(const std::string &label) {
    auto it = std::make_unique<MenuItem>();
    it->kind = MenuItem::Kind::Nop;
    it->label = label;
    it->enabled = false;
    items.push_back(std::move(it));
    return *items.back();
}

int Menu::rowsPerColumn() const { return std::max(1, m_rows); }

void Menu::layout() {
    const MenuTheme &t = server.theme.menu;
    m_itemH = t.effectiveItemHeight();
    m_titleH = showTitle ? t.effectiveTitleHeight() : 0;
    int bw = t.borderWidth;

    // widest item; a number item at its widest value (its lowest or
    // highest), so the menu does not cut it off when the number grows
    int text_w = 0;
    for (auto &it : items) {
        if (it->kind == MenuItem::Kind::Separator)
            continue;
        text_w = std::max(text_w, t.frameText.font.textWidth(it->label));
        if (it->intGet)
            for (int v : {it->intMin, it->intMax})
                text_w = std::max(text_w, t.frameText.font.textWidth(it->intLabel + ": " + std::to_string(v)));
    }
    // split into columns if taller than the output (the rows first: how
    // much room the round corners take depends on them)
    Output *o = server.outputAt(x, y);
    if (!o)
        o = server.cursorOutput();
    int max_h = o ? o->box.height - m_titleH - 3 * bw - 8 : 2000;
    int n = static_cast<int>(items.size());
    m_rows = std::max(1, std::min(n, std::max(1, max_h / std::max(1, m_itemH))));
    m_columns = std::max(1, (n + m_rows - 1) / m_rows);
    if (n == 0)
        m_rows = 0;
    height = bw + (showTitle ? m_titleH + bw : 0) + std::max(m_rows * m_itemH, n == 0 ? m_itemH : 0) + bw;

    int pad = m_itemH; // room for bullets / icons on both sides like fluxbox
    // and a gap between them and the text (as in the iconbar and the tabs)
    int base = 2 * pad + 2 * textGap() + 2 * t.bevelWidth;
    m_colW = std::max(text_w + base, 60);
    int title_w = showTitle ? t.titleText.font.textWidth(title) + 4 * t.bevelWidth + 2 * m_itemH : 0;
    m_colW = std::max(m_colW, title_w);
    // round corners leave room: the title and the rows next to a round
    // corner as much wider as their content moves in (the radius for this
    // height; a narrower menu only makes it smaller)
    if (t.corners) {
        width = m_colW * m_columns + 2 * bw;
        double r = cornerRadius(1e9, height, t.cornerRadius);
        int need = m_colW;
        if (showTitle) {
            int l = 0, rt = 0;
            rowInsets(bw, bw, m_titleH, r, l, rt);
            need = std::max(need, title_w + l + rt);
        }
        int l = 0, rt = 0;
        itemInsets(r, l, rt);
        need = std::max(need, text_w + base + l + rt);
        m_colW = need;
    }
    // session.screen0.menu.maxWidth (pixels, 0: none): longer items (a
    // window list with Firefox' page titles) end in "..."
    int max_w = server.config.scrInt("menu.maxWidth", 512);
    if (max_w > 0)
        m_colW = std::min(m_colW, std::max(max_w, 60));
    width = m_colW * m_columns + 2 * bw;
}

void Menu::itemInsets(double r, int &left, int &right) const {
    left = right = 0;
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        if (items[i]->kind == MenuItem::Kind::Separator)
            continue;
        int ix, iy, l = 0, rt = 0;
        itemRect(i, ix, iy);
        rowInsets(ix, iy, m_itemH, r, l, rt);
        left = std::max(left, l);
        right = std::max(right, rt);
    }
}

double Menu::cornerRadiusNow() const {
    return cornerRadius(width, height, server.theme.menu.cornerRadius);
}

// a row (or the title) at ix,iy, h high, m_colW wide: its content (inside
// the bevel) inside the round corners' curves
void Menu::rowInsets(int ix, int iy, int h, double r, int &left, int &right) const {
    const MenuTheme &t = server.theme.menu;
    left = right = 0;
    if (!t.corners)
        return;
    int b = std::max(1, t.bevelWidth);
    cornerInsets(width, height, t.corners, r, ix, iy + b, m_colW, std::max(1, h - 2 * b), left, right);
}

// between the icon (or bullet) column and the text: max(4, a quarter of an
// item's height), like the icon-to-title gap of the iconbar and the tabs
int Menu::textGap() const { return std::max(4, m_itemH / 4); }

void Menu::itemRect(int index, int &ix, int &iy) const {
    const MenuTheme &t = server.theme.menu;
    int bw = t.borderWidth;
    int col = index / rowsPerColumn();
    int row = index % rowsPerColumn();
    ix = bw + col * m_colW;
    iy = bw + (showTitle ? m_titleH + bw : 0) + row * m_itemH;
}

void Menu::render() {
    if (!m_tree)
        return;
    for (auto &it : items)
        if (it->intGet)
            it->label = it->intLabel + ": " + std::to_string(std::clamp(it->intGet(), it->intMin, it->intMax));
    const MenuTheme &t = server.theme.menu;
    double scale = server.renderScale;
    m_image->setCorners(t.corners, cornerRadius(width, height, t.cornerRadius)); // menu.roundCorners
    m_image->draw(width, height, scale, [&](cairo_t *cr) {
        int bw = t.borderWidth;
        cairo_set_source_rgb(cr, t.borderColor.rf(), t.borderColor.gf(), t.borderColor.bf());
        cairo_paint(cr);
        int inner_w = width - 2 * bw;
        int fy = bw;
        double r = cornerRadiusNow();
        // inside the border, its round corners a border's width less round:
        // the border follows the curve
        clipRounded(cr, bw, bw, inner_w, height - 2 * bw, t.corners, r - bw);
        if (showTitle) {
            t.title.render(cr, bw, bw, inner_w, m_titleH, scale);
            int l = 0, rt = 0;
            rowInsets(bw, bw, m_titleH, r, l, rt);
            t.titleText.font.drawInBox(cr, title, bw + l, bw, inner_w - l - rt, m_titleH, t.titleText.justify,
                                       t.titleText.color, t.bevelWidth + 2);
            fy += m_titleH + bw;
        }
        int frame_h = height - fy - bw;
        t.frame.render(cr, bw, fy, inner_w, frame_h, scale);

        int li = 0, ri = 0;
        itemInsets(r, li, ri);
        for (int i = 0; i < static_cast<int>(items.size()); ++i) {
            const MenuItem &it = *items[i];
            int ix, iy;
            itemRect(i, ix, iy);
            bool hl = i == selected && it.enabled && it.kind != MenuItem::Kind::Separator;
            if (hl)
                t.hilite.render(cr, ix, iy, m_colW, m_itemH, scale);
            // the round corners: its content moved in (the row drawn as if
            // it started li later and ended ri earlier), as all rows
            int cw = m_colW - li - ri;
            ix += li;
            if (it.kind == MenuItem::Kind::Separator) {
                double sy = iy + m_itemH / 2.0;
                const Color &c = t.frameText.color;
                cairo_set_source_rgba(cr, c.rf(), c.gf(), c.bf(), 0.6);
                cairo_rectangle(cr, ix + t.bevelWidth + 2, std::floor(sy), cw - 2 * (t.bevelWidth + 2), 1);
                cairo_fill(cr);
                continue;
            }
            const TextStyle &ts = hl ? t.hiliteText : t.frameText;
            Color tc = it.enabled || it.kind == MenuItem::Kind::Submenu ? ts.color : t.disableColor;
            int pad = m_itemH, gap = textGap();
            t.frameText.font.drawInBox(cr, it.label, ix + pad + gap, iy, cw - 2 * (pad + gap), m_itemH, ts.justify,
                                       tc, 0);

            // icon on the left
            bool has_icon = false;
            if (!it.icon.empty() || it.iconImage) {
                int isz = m_itemH - 2 * std::max(1, t.bevelWidth);
                int px = static_cast<int>(std::ceil(isz * scale));
                if (it.iconImage) {
                    if (cairo_surface_t *img = it.iconImage(px)) {
                        paintIcon(cr, img, ix + (pad - isz) / 2, iy + (m_itemH - isz) / 2, isz);
                        has_icon = true;
                    }
                } else if (cairo_surface_t *img = loadImage(it.icon, px, px)) {
                    cairo_save(cr);
                    cairo_translate(cr, ix + (pad - isz) / 2, iy + (m_itemH - isz) / 2);
                    paintImage(cr, img, isz, isz, FillMode::Aspect);
                    cairo_restore(cr);
                    cairo_surface_destroy(img);
                    has_icon = true;
                }
            }
            // check mark for toggles / current selections (on the right
            // when an icon is on the left)
            if (it.selected && it.selected()) {
                double s = m_itemH / 3.0;
                double cx = !has_icon && it.icon.empty() ? ix + (pad - s) / 2 : ix + cw - pad + (pad - s) / 2;
                cairo_set_source_rgb(cr, tc.rf(), tc.gf(), tc.bf());
                cairo_rectangle(cr, std::floor(cx), std::floor(iy + (m_itemH - s) / 2), std::ceil(s), std::ceil(s));
                cairo_fill(cr);
            }
            // submenu bullet
            if (it.kind == MenuItem::Kind::Submenu && t.bullet != MenuTheme::Bullet::Empty) {
                double s = std::max(3.0, std::floor(m_itemH / 3.0));
                double bx = t.bulletLeft ? ix + (pad - s) / 2 : ix + cw - pad + (pad - s) / 2;
                double by = iy + (m_itemH - s) / 2;
                cairo_set_source_rgb(cr, tc.rf(), tc.gf(), tc.bf());
                switch (t.bullet) {
                case MenuTheme::Bullet::Square:
                    cairo_rectangle(cr, std::floor(bx), std::floor(by), s, s);
                    break;
                case MenuTheme::Bullet::Diamond:
                    cairo_move_to(cr, bx + s / 2, by);
                    cairo_line_to(cr, bx + s, by + s / 2);
                    cairo_line_to(cr, bx + s / 2, by + s);
                    cairo_line_to(cr, bx, by + s / 2);
                    cairo_close_path(cr);
                    break;
                case MenuTheme::Bullet::Triangle:
                default:
                    if (t.bulletLeft) {
                        cairo_move_to(cr, bx + s, by);
                        cairo_line_to(cr, bx, by + s / 2);
                        cairo_line_to(cr, bx + s, by + s);
                    } else {
                        cairo_move_to(cr, bx, by);
                        cairo_line_to(cr, bx + s, by + s / 2);
                        cairo_line_to(cr, bx, by + s);
                    }
                    cairo_close_path(cr);
                    break;
                }
                cairo_fill(cr);
            }
        }
    });
    int alpha = server.config.scrInt("menu.alpha", 255);
    m_image->setOpacity(std::clamp(alpha, 0, 255) / 255.0f);
}

void Menu::show(int sx, int sy, Menu *p) {
    if (populate) {
        items.clear();
        populate(*this);
    }
    if (p)
        parent = p;
    if (!m_tree) {
        m_tree = wlr_scene_tree_create(server.menuTree);
        m_tree->node.data = &tag;
        m_image = std::make_unique<SceneImage>(m_tree);
        m_image->node()->data = &tag;
    }
    place(sx, sy, p);
    if (!p)
        selected = -1;
    wlr_scene_node_set_enabled(&m_tree->node, true);
    wlr_scene_node_raise_to_top(&m_tree->node);
    m_visible = true;
    render();
}

void Menu::place(int sx, int sy, Menu *p) {
    x = sx;
    y = sy;
    layout();
    // keep on the output
    Output *o = server.outputAt(sx, sy);
    if (!o)
        o = server.cursorOutput();
    if (o) {
        wlr_box b = o->box;
        if (x + width > b.x + b.width)
            x = p ? p->x - width : b.x + b.width - width;
        if (y + height > b.y + b.height)
            y = b.y + b.height - height;
        x = std::max(x, b.x);
        y = std::max(y, b.y);
    }
    wlr_scene_node_set_position(&m_tree->node, x, y);
}

void Menu::restyle() {
    if (m_visible)
        restyleAt(x, y, nullptr);
}

void Menu::restyleAt(int sx, int sy, Menu *p) {
    place(sx, sy, p);
    render();
    if (!openSubmenu)
        return;
    for (int i = 0; i < static_cast<int>(items.size()); ++i)
        if (items[i]->submenu.get() == openSubmenu) {
            int qx, qy;
            submenuPosition(i, *openSubmenu, qx, qy);
            openSubmenu->restyleAt(qx, qy, this);
            return;
        }
}

void Menu::submenuPosition(int index, const Menu &sub, int &sx, int &sy) const {
    int ix, iy;
    itemRect(index, ix, iy);
    sx = x + width;
    sy = y + iy - (sub.showTitle ? server.theme.menu.effectiveTitleHeight() + server.theme.menu.borderWidth : 0);
}

void Menu::hide() {
    if (openSubmenu) {
        openSubmenu->hide();
        openSubmenu = nullptr;
    }
    if (m_subTimer) {
        wl_event_source_remove(m_subTimer);
        m_subTimer = nullptr;
    }
    if (m_tree)
        wlr_scene_node_set_enabled(&m_tree->node, false);
    m_visible = false;
    selected = -1;
}

bool Menu::contains(double lx, double ly) const {
    return m_visible && lx >= x && lx < x + width && ly >= y && ly < y + height;
}

Menu *Menu::menuAt(double lx, double ly) {
    if (openSubmenu)
        if (Menu *m = openSubmenu->menuAt(lx, ly))
            return m;
    return contains(lx, ly) ? this : nullptr;
}

int Menu::itemAt(double lx, double ly) const {
    if (!contains(lx, ly))
        return -1;
    const MenuTheme &t = server.theme.menu;
    double mx = lx - x, my = ly - y;
    int bw = t.borderWidth;
    if (showTitle && my < bw + m_titleH)
        return -2;
    int top = bw + (showTitle ? m_titleH + bw : 0);
    if (my < top)
        return -1;
    int col = static_cast<int>((mx - bw) / std::max(1, m_colW));
    int row = static_cast<int>((my - top) / std::max(1, m_itemH));
    if (row >= rowsPerColumn())
        return -1;
    int idx = col * rowsPerColumn() + row;
    return idx >= 0 && idx < static_cast<int>(items.size()) ? idx : -1;
}

bool Menu::selectable(int i) const {
    if (i < 0 || i >= static_cast<int>(items.size()))
        return false;
    const MenuItem &it = *items[i];
    return it.kind == MenuItem::Kind::Submenu || (it.enabled && it.kind == MenuItem::Kind::Normal);
}

void Menu::select(int index, bool open_now) {
    if (index == selected) {
        if (open_now)
            openSelectedSubmenu(false);
        return;
    }
    selected = index;
    render();
    if (openSubmenu && (index < 0 || items[index]->submenu.get() != openSubmenu)) {
        openSubmenu->hide();
        openSubmenu = nullptr;
    }
    if (index >= 0 && items[index]->kind == MenuItem::Kind::Submenu) {
        if (open_now)
            openSelectedSubmenu(false);
        else
            scheduleSubmenu();
    }
}

void Menu::scheduleSubmenu() {
    int delay = server.config.scrInt("menuDelay", 200);
    if (delay <= 0) {
        openSelectedSubmenu(false);
        return;
    }
    if (!m_subTimer)
        m_subTimer = wl_event_loop_add_timer(server.loop, [](void *d) -> int {
            static_cast<Menu *>(d)->openSelectedSubmenu(false);
            return 0;
        }, this);
    wl_event_source_timer_update(m_subTimer, delay);
}

void Menu::openSelectedSubmenu(bool select_first) {
    if (selected < 0 || selected >= static_cast<int>(items.size()))
        return;
    MenuItem &it = *items[selected];
    if (!it.submenu)
        return;
    if (openSubmenu && openSubmenu != it.submenu.get())
        openSubmenu->hide();
    openSubmenu = it.submenu.get();
    openSubmenu->targetWindow = targetWindow;
    int sub_x, sub_y;
    submenuPosition(selected, *openSubmenu, sub_x, sub_y);
    openSubmenu->show(sub_x, sub_y, this);
    if (select_first) {
        openSubmenu->selected = -1;
        openSubmenu->moveSelection(1);
    }
}

void Menu::activate(int index, bool from_keyboard) {
    if (index < 0 || index >= static_cast<int>(items.size()))
        return;
    MenuItem &it = *items[index];
    if (it.kind == MenuItem::Kind::Submenu) {
        // some submenu entries (workspaces) also do something when clicked
        if (!from_keyboard && it.action) {
            auto action = it.action;
            server.hideMenus();
            CmdContext ctx;
            action(server, ctx);
            return;
        }
        select(index, true);
        if (from_keyboard)
            openSelectedSubmenu(true);
        return;
    }
    if (!it.enabled || it.kind != MenuItem::Kind::Normal)
        return;
    CmdContext ctx;
    ctx.win = targetWindow;
    ctx.fromKeyboard = from_keyboard;
    ctx.x = server.cursor->x;
    ctx.y = server.cursor->y;
    bool close = it.closeOnActivate;
    // run after hiding: the command may rebuild or destroy menus
    auto *cmd = it.command.get();
    auto action = it.action;
    if (close)
        server.hideMenus();
    if (cmd)
        cmd->execute(server, ctx);
    else if (action)
        action(server, ctx);
    if (!close)
        render();
}

void Menu::moveSelection(int dir) {
    int n = static_cast<int>(items.size());
    if (n == 0)
        return;
    int i = selected;
    for (int k = 0; k < n; ++k) {
        i = i < 0 ? (dir > 0 ? 0 : n - 1) : ((i + dir) % n + n) % n;
        if (selectable(i)) {
            select(i, false);
            return;
        }
    }
}

bool Menu::handleKey(uint32_t sym) {
    // the deepest open submenu gets the key
    if (openSubmenu && openSubmenu->selected >= 0)
        return openSubmenu->handleKey(sym);
    // a number item: Left and Right change it
    if (selected >= 0 && items[selected]->intGet &&
        (sym == XKB_KEY_Left || sym == XKB_KEY_Right || sym == XKB_KEY_KP_Left || sym == XKB_KEY_KP_Right))
        return adjustInt(selected, sym == XKB_KEY_Right || sym == XKB_KEY_KP_Right ? 1 : -1);
    switch (sym) {
    case XKB_KEY_Up:
    case XKB_KEY_KP_Up:
        moveSelection(-1);
        return true;
    case XKB_KEY_Down:
    case XKB_KEY_KP_Down:
    case XKB_KEY_Tab:
        moveSelection(1);
        return true;
    case XKB_KEY_Right:
        if (selected >= 0 && items[selected]->submenu)
            openSelectedSubmenu(true);
        return true;
    case XKB_KEY_Left:
        if (parent) {
            hide();
            parent->openSubmenu = nullptr;
            parent->render();
        }
        return true;
    case XKB_KEY_Return:
    case XKB_KEY_KP_Enter:
    case XKB_KEY_space:
        if (selected >= 0)
            activate(selected, true);
        return true;
    case XKB_KEY_Escape:
        server.hideMenus();
        return true;
    case XKB_KEY_Home:
        selected = -1;
        moveSelection(1);
        return true;
    case XKB_KEY_End:
        selected = -1;
        moveSelection(-1);
        return true;
    default:
        break;
    }
    // type-ahead: jump to the next item starting with the typed letter
    uint32_t lower = xkb_keysym_to_lower(sym);
    char buf[8] = {};
    if (xkb_keysym_to_utf8(lower, buf, sizeof buf) > 1) {
        int n = static_cast<int>(items.size());
        for (int k = 1; k <= n; ++k) {
            int i = ((selected < 0 ? -1 : selected) + k) % n;
            if (!selectable(i) || items[i]->label.empty())
                continue;
            char c = static_cast<char>(std::tolower(static_cast<unsigned char>(items[i]->label[0])));
            if (c == buf[0]) {
                select(i, false);
                return true;
            }
        }
    }
    return true; // menus swallow all keys while open
}

} // namespace fbwl
