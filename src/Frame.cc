// Frame.cc - window decorations.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Frame.hh"
#include "Corners.hh"
#include "Client.hh"
#include "Image.hh"
#include "Server.hh"
#include "StringUtil.hh"
#include "Window.hh"

#include <algorithm>
#include <cmath>

namespace fbwl {

namespace {
constexpr int GRIP_WIDTH = 20;

void setRectColor(wlr_scene_rect *r, const Color &c) {
    float col[4] = {float(c.rf()), float(c.gf()), float(c.bf()), 1.0f};
    wlr_scene_rect_set_color(r, col);
}
} // namespace

std::vector<ButtonType> parseButtons(const std::string &s) {
    std::vector<ButtonType> out;
    for (const auto &tok : splitWs(s)) {
        std::string t = toLower(tok);
        if (t == "close")
            out.push_back(ButtonType::Close);
        else if (t == "maximize")
            out.push_back(ButtonType::Maximize);
        else if (t == "minimize" || t == "iconify")
            out.push_back(ButtonType::Minimize);
        else if (t == "shade")
            out.push_back(ButtonType::Shade);
        else if (t == "stick")
            out.push_back(ButtonType::Stick);
        else if (t == "menuicon")
            out.push_back(ButtonType::MenuIcon);
        else if (t == "lhalf")
            out.push_back(ButtonType::LHalf);
        else if (t == "rhalf")
            out.push_back(ButtonType::RHalf);
    }
    return out;
}

Frame::Frame(Window &w) : m_win(w) {
    float black[4] = {0, 0, 0, 1};
    for (auto &p : m_pieces) {
        p = std::make_unique<SceneImage>(w.tree);
        p->node()->data = &w.tag;
        p->setEnabled(false);
    }
    for (wlr_scene_rect *&r : m_sides) {
        r = wlr_scene_rect_create(w.tree, 1, 1, black);
        r->node.data = &w.tag;
    }
    m_clientBgTree = wlr_scene_tree_create(w.tree);
    m_clientBg = wlr_scene_rect_create(m_clientBgTree, 1, 1, black);
    m_title = std::make_unique<SceneImage>(w.tree);
    m_handle = std::make_unique<SceneImage>(w.tree);
    m_clientBg->node.data = &w.tag;
    m_title->node()->data = &w.tag;
    m_handle->node()->data = &w.tag;
    setButtonLayout(parseButtons(w.server.config.scr("titlebar.left", "Stick")),
                    parseButtons(w.server.config.scr("titlebar.right", "Shade Minimize Maximize Close")));
}

Frame::~Frame() {
    m_title.reset();
    m_handle.reset();
    for (auto &p : m_pieces)
        p.reset();
    // m_sides / m_clientBg(Tree) are destroyed together with the window tree
}

void Frame::setButtonLayout(std::vector<ButtonType> l, std::vector<ButtonType> r) {
    m_left = std::move(l);
    m_right = std::move(r);
}

bool Frame::buttonAllowed(ButtonType t) const {
    unsigned d = m_win.deco;
    switch (t) {
    case ButtonType::Close: return d & DECO_CLOSE;
    case ButtonType::Maximize: return d & DECO_MAXIMIZE;
    case ButtonType::Minimize: return d & DECO_ICONIFY;
    case ButtonType::Shade: return d & DECO_SHADE;
    case ButtonType::Stick: return d & DECO_STICKY;
    case ButtonType::MenuIcon: return d & DECO_MENU;
    default: return true;
    }
}

void Frame::layout() {
    const WindowTheme &th = m_win.server.theme.window;
    const WindowFocusTheme &ft = m_win.focusedState ? th.focus : th.unfocus;
    borderWidth = m_win.hasBorder() ? ft.borderWidth : 0;
    titleHeight = m_win.hasTitlebar() ? th.effectiveTitleHeight() : 0;
    handleHeight = m_win.hasHandle() ? th.handleWidth : 0;
    int bw = borderWidth;

    left = right = bw;
    top = bw + (titleHeight > 0 ? titleHeight + bw : 0);
    bottom = bw + (handleHeight > 0 ? handleHeight + bw : 0);
    if (m_win.shaded && titleHeight > 0)
        bottom = 0; // client area collapses, see frame height

    const int W = m_win.w;
    const int fw = m_win.frameWidth();
    const int fh = m_win.frameHeight();

    // the border: at the titlebar and the handle in their pictures (round
    // corners are cut out of those), the rest of it here. Like fluxbox, the
    // top corners are round with a titlebar, the bottom ones with a handle
    // (a shaded window's too: its titlebar picture is all of it)
    bool shaded_title = m_win.shaded && titleHeight > 0;
    int side_top = titleHeight > 0 ? top : 0;
    int side_bottom = handleHeight > 0 ? top + m_win.h : fh;
    auto side = [&](int i, int x, int y, int w, int h) {
        wlr_scene_node_set_position(&m_sides[i]->node, x, y);
        wlr_scene_rect_set_size(m_sides[i], std::max(1, w), std::max(1, h));
        setRectColor(m_sides[i], ft.borderColor);
        wlr_scene_node_set_enabled(&m_sides[i]->node, w > 0 && h > 0);
    };
    // not along a round corner's curve: the titlebar and handle pictures,
    // and beside the client the corner pieces, have it there
    int r = static_cast<int>(std::ceil(frameRadius()));
    unsigned round = titleCorners() | handleCorners();
    auto sideFrom = [&](unsigned corner) { return std::max(side_top, round & corner ? r : 0); };
    auto sideTo = [&](unsigned corner) { return std::min(side_bottom, round & corner ? fh - r : fh); };
    int l0 = sideFrom(CornerTopLeft), l1 = sideTo(CornerBottomLeft);
    int r0 = sideFrom(CornerTopRight), r1 = sideTo(CornerBottomRight);
    side(0, 0, l0, bw, shaded_title ? 0 : l1 - l0);
    side(1, fw - bw, r0, bw, shaded_title ? 0 : r1 - r0);
    side(2, 0, 0, fw, titleHeight > 0 ? 0 : bw);
    side(3, 0, fh - bw, fw, handleHeight > 0 || shaded_title ? 0 : bw);

    bool show_client = !m_win.shaded || titleHeight == 0;
    wlr_scene_node_set_position(&m_clientBg->node, left, top);
    wlr_scene_rect_set_size(m_clientBg, W, m_win.h);
    setRectColor(m_clientBg, ft.frameColor);
    wlr_scene_node_set_enabled(&m_clientBg->node, show_client);
#ifdef FBWL_ROUNDED_CLIP
    // the client's round corners (the frame colour behind it with them)
    wlr_box clip;
    float radius[4];
    if (clientRoundedClip(clip, radius))
        wlr_scene_tree_set_rounded_clip(m_clientBgTree, &clip, radius);
    else
        wlr_scene_tree_set_rounded_clip(m_clientBgTree, nullptr, nullptr);
#endif
    layoutCornerPieces(fw, fh);
    m_win.roundClients(); // the client's corners with the frame's

    // titlebar layout
    buttons.clear();
    tabs.clear();
    if (titleHeight > 0) {
        int bev = th.bevelWidth;
        buttonSize = std::max(1, titleHeight - 2 * bev);
        // round corners leave room: the buttons and tabs at the ends start
        // inside their curve (with a big radius the first one moves in)
        int in_left = 0, in_right = 0;
        cornerInsets(fw, fh, titleCorners(), titleRadius(), bw + bev, bw + bev, W - 2 * bev, buttonSize, in_left,
                     in_right);
        int nx = bev + in_left;
        for (ButtonType t : m_left) {
            if (!buttonAllowed(t))
                continue;
            buttons.push_back({t, nx});
            nx += buttonSize + bev;
        }
        nx += bev;
        int nright = 0;
        for (ButtonType t : m_right)
            if (buttonAllowed(t))
                ++nright;
        int space = W - nx - nright * (buttonSize + bev) - bev - in_right;
        if (space <= 0)
            space = 1;
        labelX = nx;
        labelW = space;
        nx += space + bev;
        for (ButtonType t : m_right) {
            if (!buttonAllowed(t))
                continue;
            buttons.push_back({t, nx});
            nx += buttonSize + bev;
        }
        size_t n = std::max<size_t>(1, m_win.clients.size());
        int tw = labelW / static_cast<int>(n);
        for (size_t i = 0; i < n; ++i) {
            int tx = labelX + static_cast<int>(i) * tw;
            int ww = i + 1 == n ? labelW - static_cast<int>(i) * tw : tw;
            tabs.push_back({tx, ww});
        }
        m_title->setPosition(0, 0);
        m_title->setEnabled(true);
    } else {
        m_title->setEnabled(false);
    }

    if (handleHeight > 0) {
        m_handle->setPosition(0, top + m_win.h);
        m_handle->setEnabled(true);
    } else {
        m_handle->setEnabled(false);
    }
    render();
}

void Frame::render() {
    double scale = m_win.server.renderScale;
    const WindowTheme &th = m_win.server.theme.window;
    const Color &border = (m_win.focusedState ? th.focus : th.unfocus).borderColor;
    int bw = borderWidth, fw = m_win.frameWidth();
    // the style's round corners, with each drawing (a new style, or the
    // overlay's, is drawn without a new layout)
    m_title->setCorners(titleCorners(), titleRadius());
    m_handle->setCorners(handleCorners(), handleRadius());
    // a picture of the frame's width at y (frame coordinates): the border
    // around the part (and the line between it and the client), the part
    // inside the frame's inside (a border's width in, that much less round:
    // the border follows the curve, also where it goes on past the picture)
    int fh = m_win.frameHeight();
    auto withBorder = [&](cairo_t *cr, int y, int partH, unsigned corners, double radius, auto &&part) {
        cairo_set_source_rgb(cr, border.rf(), border.gf(), border.bf());
        cairo_paint(cr);
        clipRounded(cr, bw, bw - y, fw - 2 * bw, fh - 2 * bw, corners, radius - bw);
        cairo_rectangle(cr, bw, bw, m_win.w, partH);
        cairo_clip(cr);
        cairo_translate(cr, bw, bw);
        part(cr);
    };
    if (titleHeight > 0)
        m_title->draw(fw, top, scale, [&](cairo_t *cr) {
            withBorder(cr, 0, titleHeight, titleCorners(), titleRadius(),
                       [&](cairo_t *c) { drawTitlebar(c, m_win.w, titleHeight, scale); });
        });
    if (handleHeight > 0)
        m_handle->draw(fw, bottom, scale, [&](cairo_t *cr) {
            withBorder(cr, top + m_win.h, handleHeight, handleCorners(), handleRadius(),
                       [&](cairo_t *c) { drawHandle(c, m_win.w, handleHeight, scale); });
        });
    // the corner pieces: the border band between the frame's curve and its
    // inside's, the rest transparent (the client is above them)
    double R = frameRadius();
    int side = static_cast<int>(std::ceil(R));
    for (int i = 0; i < 4; ++i) {
        SceneImage &p = *m_pieces[i];
        if (!m_pieceOn[i])
            continue;
        bool right = i == 1 || i == 2, below = i == 2 || i == 3;
        double cx = right ? side - R : R, cy = below ? side - R : R;
        p.draw(side, side, scale, [&](cairo_t *cr) {
            cairo_set_source_rgb(cr, border.rf(), border.gf(), border.bf());
            cairo_paint(cr);
            if (R - bw > 0) {
                cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
                cairo_arc(cr, cx, cy, R - bw, 0, 2 * M_PI);
                cairo_fill(cr);
            }
        });
    }
    m_lastW = m_win.w;
    m_lastTitleH = titleHeight;
    m_lastHandleH = handleHeight;
    m_win.server.refreshTooltipSoon(); // a title (cut off or not) may have changed under the pointer
}

// like fluxbox: the top corners round with a titlebar, the bottom ones with
// a handle, a shaded window's at its titlebar's bottom
unsigned Frame::titleCorners() const {
    if (titleHeight == 0)
        return 0; // no titlebar (fullscreen, a decoration less window): square
    unsigned round = m_win.server.theme.window.corners;
    unsigned c = round & (CornerTopLeft | CornerTopRight);
    if (m_win.shaded && titleHeight > 0 && (m_win.deco & DECO_HANDLE))
        c |= round & (CornerBottomLeft | CornerBottomRight);
    return c;
}

unsigned Frame::handleCorners() const {
    return handleHeight > 0 ? m_win.server.theme.window.corners & (CornerBottomLeft | CornerBottomRight) : 0;
}

double Frame::frameRadius() const {
    return cornerRadius(m_win.frameWidth(), m_win.frameHeight(), m_win.server.theme.window.cornerRadius);
}

bool Frame::roundsClient() const { return m_win.server.roundsContent(); }

// With the client rounded too a corner is the frame's radius; without, it
// stays in its picture: at most as round as the titlebar (or handle) is high
double Frame::titleRadius() const {
    return roundsClient() ? frameRadius() : std::min(frameRadius(), static_cast<double>(top));
}

double Frame::handleRadius() const {
    return roundsClient() ? frameRadius() : std::min(frameRadius(), static_cast<double>(bottom));
}

bool Frame::clientRoundedClip(wlr_box &box, float radius[4]) const {
    if (!roundsClient() || (m_win.shaded && titleHeight > 0))
        return false;
    int bw = borderWidth, fw = m_win.frameWidth(), fh = m_win.frameHeight();
    double inner = frameRadius() - bw;
    unsigned round = titleCorners() | handleCorners();
    // a top corner's curve reaches the client when it is lower than the
    // titlebar, a bottom one's when it is higher than the handle
    double above = top - bw, below = bottom - bw;
    const unsigned bits[4] = {CornerTopLeft, CornerTopRight, CornerBottomRight, CornerBottomLeft};
    bool any = false;
    for (int i = 0; i < 4; ++i) {
        bool reaches = (round & bits[i]) && inner > (i < 2 ? above : below);
        radius[i] = reaches ? static_cast<float>(inner) : 0.0f;
        any |= reaches;
    }
    box = {bw, bw, fw - 2 * bw, fh - 2 * bw};
    return any;
}

// where a round corner's curve is beyond the titlebar and handle pictures
// (the client rounded with it), a piece with the border along it
void Frame::layoutCornerPieces(int fw, int fh) {
    double R = frameRadius();
    int side = static_cast<int>(std::ceil(R));
    unsigned round = titleCorners() | handleCorners();
    const unsigned bits[4] = {CornerTopLeft, CornerTopRight, CornerBottomRight, CornerBottomLeft};
    bool shaded_title = m_win.shaded && titleHeight > 0;
    for (int i = 0; i < 4; ++i) {
        SceneImage &p = *m_pieces[i];
        bool beyond = i < 2 ? R > top : R > bottom;
        bool on = roundsClient() && !shaded_title && borderWidth > 0 && side > 0 && (round & bits[i]) && beyond;
        m_pieceOn[i] = on;
        p.setEnabled(on);
        if (!on) {
            p.clear();
            continue;
        }
        bool right = i == 1 || i == 2, below = i == 2 || i == 3;
        p.setPosition(right ? fw - side : 0, below ? fh - side : 0);
        p.setCorners(bits[i], R); // drawn with the frame (render)
    }
}

void Frame::setPressedButton(int index) {
    if (m_pressed == index)
        return;
    m_pressed = index;
    render();
}

void Frame::drawTitlebar(cairo_t *cr, int W, int H, double scale) {
    const WindowTheme &th = m_win.server.theme.window;
    bool f = m_win.focusedState || m_win.flashOn();
    const WindowFocusTheme &ft = f ? th.focus : th.unfocus;

    ft.title.render(cr, 0, 0, W, H, scale);

    // tabs / label
    int bev = th.bevelWidth;
    size_t n = std::max<size_t>(1, m_win.clients.size());
    bool use_pixmap = m_win.server.config.scrBool("tabs.usePixmap", true);
    for (size_t i = 0; i < tabs.size() && i < n; ++i) {
        TabPos &tp = tabs[i];
        bool active = i == m_win.activeIndex;
        const Texture *tex;
        Color tc;
        if (active) {
            tex = f ? &th.focus.label : (n > 1 ? &th.labelActive : &th.unfocus.label);
            tc = f ? th.focus.labelText : (n > 1 ? th.labelActiveText : th.unfocus.labelText);
        } else {
            tex = &th.unfocus.label;
            tc = th.unfocus.labelText;
        }
        tex->render(cr, tp.x, bev, tp.w, buttonSize, scale);
        std::string text;
        if (i < m_win.clients.size())
            text = m_win.clients[i]->displayTitle();
        if (n == 1)
            text = m_win.title();
        int pad = bev + 1;
        // the client's icon on the left of its tab (tabs.usePixmap)
        int text_x = tp.x, text_w = tp.w;
        if (use_pixmap && i < m_win.clients.size()) {
            int m = std::max(1, buttonSize / 8);
            int side = buttonSize - 2 * m;
            if (side >= 4 && tp.w >= 2 * buttonSize) {
                int px = static_cast<int>(std::lround(side * scale));
                if (cairo_surface_t *ic = m_win.clients[i]->icon(px)) {
                    paintIcon(cr, ic, tp.x + m, bev + m, side);
                    // the title one gap after the icon, as in the iconbar
                    // (drawInBox adds its padding before the text)
                    int gap = std::max(4, side / 4);
                    text_x += side + m + gap - pad;
                    text_w -= side + m + gap - pad;
                }
            }
        }
        th.font.drawInBox(cr, text, text_x, bev, text_w, buttonSize, th.justify, tc, pad);
        tp.cut = !th.font.fitsIn(text, text_w, pad);
        tp.text = text;
    }
    // a line between the tabs (styles like Operation draw the labels
    // parentrelative: the tabs had no visible limits)
    if (n > 1 && th.tabBorderWidth > 0) {
        const WindowFocusTheme &ft = f ? th.focus : th.unfocus;
        const Color &lc = th.tabBorderColorSet ? th.tabBorderColor : ft.borderColor;
        cairo_set_source_rgba(cr, lc.rf(), lc.gf(), lc.bf(), lc.af());
        int lw = th.tabBorderWidth;
        for (size_t i = 1; i < tabs.size() && i < n; ++i)
            cairo_rectangle(cr, tabs[i].x - lw / 2, bev, lw, buttonSize);
        cairo_fill(cr);
    }

    for (size_t i = 0; i < buttons.size(); ++i)
        drawButton(cr, buttons[i].type, buttons[i].x, bev, buttonSize, scale,
                   static_cast<int>(i) == m_pressed);
}

void Frame::drawButton(cairo_t *cr, ButtonType t, int x, int y, int s, double scale, bool pressed) {
    const WindowTheme &th = m_win.server.theme.window;
    const WindowFocusTheme &ft = m_win.focusedState ? th.focus : th.unfocus;
    if (pressed)
        th.buttonPressed.render(cr, x, y, s, s, scale);
    else
        ft.button.render(cr, x, y, s, s, scale);

    // the menu button: always the style's menu icon or the menu symbol; the
    // window's icons are in the tabs (tabs.usePixmap). fluxbox shows the
    // window's icon there, so the active tab's was there twice.

    // pixmap buttons from the style take precedence
    std::string pm;
    switch (t) {
    case ButtonType::Close: pm = ft.closePm; break;
    case ButtonType::Maximize: pm = ft.maximizePm; break;
    case ButtonType::Minimize: pm = ft.iconifyPm; break;
    case ButtonType::Shade: pm = m_win.shaded ? ft.unshadePm : ft.shadePm; break;
    case ButtonType::Stick: pm = m_win.sticky ? ft.stuckPm : ft.stickPm; break;
    case ButtonType::MenuIcon: pm = ft.menuiconPm; break;
    default: break;
    }
    if (!pm.empty()) {
        if (cairo_surface_t *img = loadImage(pm)) {
            cairo_save(cr);
            cairo_translate(cr, x, y);
            paintImage(cr, img, s, s, FillMode::Center);
            cairo_restore(cr);
            cairo_surface_destroy(img);
            return;
        }
    }

    const Color &c = ft.buttonPic;
    cairo_save(cr);
    cairo_set_source_rgb(cr, c.rf(), c.gf(), c.bf());
    double lw = std::max(1.0, std::round(scale)) / scale;
    cairo_set_line_width(cr, lw);
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_NONE);
    // fluxbox draws its pictures in the inner 3/4 of the button
    double m = std::floor(s / 4.0);
    if (m < 2)
        m = 2;
    double x0 = x + m, y0 = y + m, x1 = x + s - m, y1 = y + s - m;
    double half = lw / 2;
    switch (t) {
    case ButtonType::Close:
        cairo_set_antialias(cr, CAIRO_ANTIALIAS_DEFAULT);
        cairo_set_line_width(cr, lw * 1.5);
        cairo_move_to(cr, x0, y0);
        cairo_line_to(cr, x1, y1);
        cairo_move_to(cr, x1, y0);
        cairo_line_to(cr, x0, y1);
        cairo_stroke(cr);
        break;
    case ButtonType::Maximize:
        cairo_rectangle(cr, x0 + half, y0 + half, x1 - x0 - lw, y1 - y0 - lw);
        cairo_stroke(cr);
        cairo_rectangle(cr, x0, y0, x1 - x0, 2 * lw); // thick top
        cairo_fill(cr);
        break;
    case ButtonType::Minimize:
        cairo_rectangle(cr, x0, y1 - 2 * lw, x1 - x0, 2 * lw);
        cairo_fill(cr);
        break;
    case ButtonType::Shade:
        if (m_win.shaded) {
            cairo_rectangle(cr, x0, y0, x1 - x0, 2 * lw);
            cairo_fill(cr);
            cairo_rectangle(cr, x0 + half, y0 + 2 * lw + half, x1 - x0 - lw, y1 - y0 - 2 * lw - lw);
            cairo_stroke(cr);
        } else {
            cairo_rectangle(cr, x0, y0, x1 - x0, 2 * lw);
            cairo_fill(cr);
        }
        break;
    case ButtonType::Stick: {
        double cs = std::max(2.0, std::floor((x1 - x0) / 2));
        double cx = x + (s - cs) / 2, cy = y + (s - cs) / 2;
        if (m_win.sticky) {
            cairo_rectangle(cr, cx, cy, cs, cs);
            cairo_fill(cr);
        } else {
            cairo_rectangle(cr, cx + half, cy + half, cs - lw, cs - lw);
            cairo_stroke(cr);
        }
        break;
    }
    case ButtonType::MenuIcon:
        for (int i = 0; i < 3; ++i) {
            double yy = y0 + (y1 - y0) * i / 2.0;
            cairo_rectangle(cr, x0, std::floor(yy) - (i == 2 ? lw : 0), x1 - x0, lw);
        }
        cairo_fill(cr);
        break;
    case ButtonType::LHalf:
        cairo_rectangle(cr, x0, y0, (x1 - x0) / 2, y1 - y0);
        cairo_fill(cr);
        break;
    case ButtonType::RHalf:
        cairo_rectangle(cr, x0 + (x1 - x0) / 2, y0, (x1 - x0) / 2, y1 - y0);
        cairo_fill(cr);
        break;
    }
    cairo_restore(cr);
}

void Frame::drawHandle(cairo_t *cr, int W, int H, double scale) {
    const WindowTheme &th = m_win.server.theme.window;
    const WindowFocusTheme &ft = m_win.focusedState ? th.focus : th.unfocus;
    ft.handle.render(cr, 0, 0, W, H, scale);
    int bw = borderWidth;
    int gw = std::min(GRIP_WIDTH, W / 3);
    // grips with a border line separating them from the handle
    if (bw > 0) {
        cairo_set_source_rgb(cr, ft.borderColor.rf(), ft.borderColor.gf(), ft.borderColor.bf());
        cairo_rectangle(cr, gw - bw, 0, bw, H);
        cairo_rectangle(cr, W - gw, 0, bw, H);
        cairo_fill(cr);
    }
    if (ft.grip.isParentRelative()) {
        // parentrelative grips simply show the handle texture
    } else {
        ft.grip.render(cr, 0, 0, gw - bw, H, scale);
        ft.grip.render(cr, W - gw + bw, 0, gw - bw, H, scale);
    }
}

FrameHit Frame::hit(double fx, double fy) const {
    FrameHit h;
    const int fw = m_win.frameWidth();
    const int fh = m_win.frameHeight();
    if (fx < 0 || fy < 0 || fx >= fw || fy >= fh)
        return h;
    int bw = borderWidth;
    const int corner = std::max(GRIP_WIDTH, titleHeight);

    auto edgesAt = [&](double px, double py) {
        uint32_t e = 0;
        if (px < corner)
            e |= WLR_EDGE_LEFT;
        else if (px >= fw - corner)
            e |= WLR_EDGE_RIGHT;
        if (py < corner)
            e |= WLR_EDGE_TOP;
        else if (py >= fh - corner)
            e |= WLR_EDGE_BOTTOM;
        // on a side border away from corners only that side resizes
        if (px < bw || px >= fw - bw) {
            if (py >= corner && py < fh - corner)
                e &= WLR_EDGE_LEFT | WLR_EDGE_RIGHT;
        } else if (py < bw || py >= fh - bw) {
            if (px >= corner && px < fw - corner)
                e &= WLR_EDGE_TOP | WLR_EDGE_BOTTOM;
        }
        return e;
    };

    if (fx < bw || fx >= fw - bw || fy < bw || fy >= fh - bw) {
        h.part = FramePart::Border;
        h.edges = edgesAt(fx, fy);
        return h;
    }
    double lx = fx - bw, ly = fy - bw;
    if (titleHeight > 0 && ly < titleHeight) {
        int bs = buttonSize;
        for (size_t i = 0; i < buttons.size(); ++i) {
            if (lx >= buttons[i].x && lx < buttons[i].x + bs) {
                h.part = FramePart::Button;
                h.button = static_cast<int>(i);
                return h;
            }
        }
        for (size_t i = 0; i < tabs.size(); ++i) {
            if (lx >= tabs[i].x && lx < tabs[i].x + tabs[i].w) {
                h.part = FramePart::Label;
                h.tab = static_cast<int>(i);
                return h;
            }
        }
        h.part = FramePart::Titlebar;
        return h;
    }
    if (titleHeight > 0 && ly < titleHeight + bw) {
        h.part = FramePart::Border;
        return h;
    }
    double cy = fy - top;
    if (!m_win.shaded && cy >= 0 && cy < m_win.h) {
        h.part = FramePart::Client;
        return h;
    }
    if (handleHeight > 0 && cy >= m_win.h + bw) {
        int gw = std::min(GRIP_WIDTH, m_win.w / 3);
        if (lx < gw) {
            h.part = FramePart::LeftGrip;
            h.edges = WLR_EDGE_LEFT | WLR_EDGE_BOTTOM;
        } else if (lx >= m_win.w - gw) {
            h.part = FramePart::RightGrip;
            h.edges = WLR_EDGE_RIGHT | WLR_EDGE_BOTTOM;
        } else {
            h.part = FramePart::Handle;
            h.edges = WLR_EDGE_BOTTOM;
        }
        return h;
    }
    h.part = FramePart::Border;
    h.edges = edgesAt(fx, fy);
    return h;
}

} // namespace fbwl
