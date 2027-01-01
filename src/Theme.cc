// Theme.cc - loading of fluxbox style files.
//
// Resource names and fallbacks follow fluxbox 1.3 (FbWinFrameTheme,
// MenuTheme, ToolbarTheme, IconbarTheme, ...), including the old blackbox
// era names (toolbar.label, toolbar.windowLabel, ...) still used by many
// styles shipped with fluxbox.
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Theme.hh"
#include "Corners.hh"
#include "StringUtil.hh"

#include <algorithm>
#include <initializer_list>

namespace fbwl {

namespace {

constexpr int TITLE_TEXT_PADDING = 1;

struct Loader {
    const ResourceDB &db;
    const std::string &dir;

    std::optional<std::string> get(std::initializer_list<std::string> names) const {
        for (const auto &n : names)
            if (auto v = db.get(n))
                return v;
        return std::nullopt;
    }

    void texture(Texture &t, std::initializer_list<std::string> names, const char *def_desc,
                 Color def_color, Color def_to) const {
        t = Texture{};
        t.setFromString(def_desc);
        t.color = def_color;
        t.colorTo = def_to;
        for (const auto &n : names) {
            if (db.get(n)) {
                t.load(db, n, dir);
                return;
            }
        }
        // no texture description, but maybe colors were given for the first name
        if (names.size() > 0)
            t.load(db, *names.begin(), dir);
    }

    Color color(std::initializer_list<std::string> names, Color def) const {
        if (auto v = get(names))
            if (auto c = Color::parse(*v))
                return *c;
        return def;
    }

    int integer(std::initializer_list<std::string> names, int def, int lo = 0, int hi = 2000) const {
        if (auto v = get(names))
            if (auto i = toInt(*v))
                return std::clamp(*i, lo, hi);
        return def;
    }

    Font font(std::initializer_list<std::string> names, const std::string &def) const {
        Font f;
        std::string used;
        for (const auto &n : names) {
            if (auto v = db.get(n)) {
                f.load(*v);
                used = n;
                break;
            }
        }
        if (used.empty())
            f.load(def);
        else {
            if (auto e = db.get(used + ".effect")) {
                std::string le = toLower(*e);
                if (le == "shadow") {
                    f.effect = Font::Effect::Shadow;
                    f.effectColor = color({used + ".shadow.color"}, Color::rgb(0, 0, 0));
                    f.shadowX = integer({used + ".shadow.x"}, 2, -20, 20);
                    f.shadowY = integer({used + ".shadow.y"}, 2, -20, 20);
                } else if (le == "halo") {
                    f.effect = Font::Effect::Halo;
                    f.effectColor = color({used + ".halo.color"}, Color::rgb(255, 255, 255));
                }
            }
        }
        return f;
    }

    Justify justify(std::initializer_list<std::string> names, Justify def) const {
        if (auto v = get(names))
            return parseJustify(*v, def);
        return def;
    }

    std::string pixmap(std::initializer_list<std::string> names) const {
        if (auto v = get(names)) {
            std::string p = expandPath(*v);
            if (p.empty())
                return {};
            if (p[0] != '/') {
                for (const std::string &cand : {dir + "/pixmaps/" + p, dir + "/" + p})
                    if (fileExists(cand))
                        return cand;
                return {};
            }
            return fileExists(p) ? p : std::string{};
        }
        return {};
    }
};

} // namespace

int WindowTheme::effectiveTitleHeight() const {
    if (titleHeight > 0)
        return titleHeight;
    int fh = font.height();
    if (fh <= 0)
        return 10;
    return fh + 2 * (bevelWidth + TITLE_TEXT_PADDING);
}

int MenuTheme::effectiveItemHeight() const {
    int pad = 2 * bevelWidth;
    int fh = std::max(frameText.font.height(), hiliteText.font.height());
    return std::clamp(std::max(std::max(pad + 1, itemHeight), fh + pad), 1, 2000);
}

int MenuTheme::effectiveTitleHeight() const {
    int pad = 2 * bevelWidth;
    return std::clamp(std::max(std::max(pad + 1, titleHeight), titleText.font.height() + pad), 1, 2000);
}

int ToolbarTheme::effectiveHeight() const {
    int h = height > 0 ? height
                       : std::max({workspaceText.font.height(), clockText.font.height(),
                                   iconFocusedText.font.height(), iconUnfocusedText.font.height()}) + 2;
    return h + 2 * bevelWidth;
}

const char *Theme::defaultStyle() {
    // A compact default resembling fluxbox' built in look.
    return R"(
toolbar: flat gradient vertical
toolbar.color: #3a3f44
toolbar.colorTo: #2a2e32
toolbar.workspace: parentrelative
toolbar.clock: parentrelative
toolbar.button: parentrelative
toolbar.button.picColor: #d0d0d0
toolbar.button.pressed: flat solid
toolbar.button.pressed.color: #202326
toolbar.iconbar.focused: flat gradient vertical
toolbar.iconbar.focused.color: #50585f
toolbar.iconbar.focused.colorTo: #3a4046
toolbar.iconbar.unfocused: parentrelative
toolbar.iconbar.empty: parentrelative
toolbar.justify: center
menu.title: flat gradient vertical
menu.title.color: #4a6d8c
menu.title.colorTo: #34506a
menu.title.textColor: #ffffff
menu.title.justify: center
menu.frame: flat solid
menu.frame.color: #e8e8e8
menu.frame.textColor: #202020
menu.frame.disableColor: #909090
menu.hilite: flat gradient vertical
menu.hilite.color: #4a6d8c
menu.hilite.colorTo: #34506a
menu.hilite.textColor: #ffffff
menu.bullet: triangle
menu.bullet.position: right
window.title.focus: flat gradient vertical
window.title.focus.color: #4a6d8c
window.title.focus.colorTo: #34506a
window.title.unfocus: flat gradient vertical
window.title.unfocus.color: #a0a0a0
window.title.unfocus.colorTo: #808080
window.label.focus: parentrelative
window.label.focus.textColor: #ffffff
window.label.unfocus: parentrelative
window.label.unfocus.textColor: #e0e0e0
window.button.focus: parentrelative
window.button.focus.picColor: #ffffff
window.button.unfocus: parentrelative
window.button.unfocus.picColor: #e0e0e0
window.button.pressed: flat solid
window.button.pressed.color: #23384b
window.handle.focus: flat solid
window.handle.focus.color: #34506a
window.handle.unfocus: flat solid
window.handle.unfocus.color: #808080
window.grip.focus: flat solid
window.grip.focus.color: #4a6d8c
window.grip.unfocus: flat solid
window.grip.unfocus.color: #a0a0a0
window.frame.focusColor: #34506a
window.frame.unfocusColor: #808080
window.justify: left
borderColor: #1a1a1a
borderWidth: 1
bevelWidth: 1
handleWidth: 4
*font: sans-9
*textColor: #e0e0e0
background: flat solid
background.color: #2e3b47
)";
}

bool Theme::load(const std::string &style_path_in, const std::string &overlay_path) {
    m_db.clear();
    m_db.merge(defaultStyle());

    bool ok = false;
    std::string style_path = expandPath(style_path_in);
    m_path = style_path;
    if (!style_path.empty()) {
        std::string file = style_path;
        if (isDirectory(style_path)) {
            m_dir = style_path;
            file = style_path + "/theme.cfg";
            if (!fileExists(file))
                file = style_path + "/" + baseName(style_path) + ".cfg";
        } else {
            m_dir = dirName(style_path);
        }
        // A style replaces the defaults entirely except for what it lacks,
        // which matches fluxbox' behaviour of using built in item defaults.
        ResourceDB style;
        if (style.mergeFile(file)) {
            ok = true;
            m_db.clear();
            m_db.merge(defaultStyle());
            m_db.merge(readFile(file));
        }
    }
    if (!overlay_path.empty())
        m_db.mergeFile(expandPath(overlay_path));
    apply();
    return ok;
}

void Theme::apply() {
    Loader L{m_db, m_dir};
    const Color black = Color::rgb(0, 0, 0), white = Color::rgb(255, 255, 255);
    const Color grey = Color::rgb(128, 128, 128);

    // --- window --------------------------------------------------------------
    WindowTheme &w = window;
    for (int f = 0; f < 2; ++f) {
        std::string e = f == 0 ? ".focus" : ".unfocus";
        WindowFocusTheme &t = f == 0 ? w.focus : w.unfocus;
        L.texture(t.title, {"window.title" + e}, "flat solid", grey, grey);
        L.texture(t.label, {"window.label" + e}, "parentrelative", grey, grey);
        L.texture(t.button, {"window.button" + e}, "parentrelative", grey, grey);
        L.texture(t.handle, {"window.handle" + e}, "flat solid", grey, grey);
        L.texture(t.grip, {"window.grip" + e}, "flat solid", grey, grey);
        t.labelText = L.color({"window.label" + e + ".textColor"}, white);
        t.buttonPic = L.color({"window.button" + e + ".picColor"}, white);
        t.frameColor = L.color({std::string("window.frame.") + (f == 0 ? "focusColor" : "unfocusColor")},
                               black);
        t.borderWidth = L.integer({"window" + e + ".borderWidth", "window.borderWidth", "borderWidth"}, 1, 0, 50);
        t.borderColor = L.color({"window" + e + ".borderColor", "window.borderColor", "borderColor"}, black);
        std::string u = f == 0 ? "" : ".unfocus";
        auto pm = [&](const char *n) {
            std::string base = std::string("window.") + n;
            return f == 0 ? L.pixmap({base + ".pixmap"}) : L.pixmap({base + u + ".pixmap", base + ".pixmap"});
        };
        t.closePm = pm("close");
        t.maximizePm = pm("maximize");
        t.iconifyPm = pm("iconify");
        t.shadePm = pm("shade");
        t.unshadePm = pm("unshade");
        t.stickPm = pm("stick");
        t.stuckPm = pm("stuck");
        t.menuiconPm = pm("menuicon");
    }
    L.texture(w.labelActive, {"window.label.active", "window.label.unfocus"}, "parentrelative", grey, grey);
    w.labelActiveText = L.color({"window.label.active.textColor", "window.label.unfocus.textColor"}, white);
    L.texture(w.buttonPressed, {"window.button.pressed"}, "flat solid", grey, grey);
    w.font = L.font({"window.font"}, "sans-9");
    w.justify = L.justify({"window.justify"}, Justify::Left);
    w.titleHeight = L.integer({"window.title.height"}, 0, 0, 200);
    w.bevelWidth = L.integer({"window.bevelWidth", "bevelWidth"}, 1, 0, 20);
    w.handleWidth = L.integer({"window.handleWidth", "handleWidth"}, 4, 0, 50);
    w.tabBorderWidth = L.integer({"window.tab.border.width"}, 1, 0, 20);
    w.tabBorderColorSet = L.get({"window.tab.border.color"}).has_value();
    if (w.tabBorderColorSet)
        w.tabBorderColor = L.color({"window.tab.border.color"}, black);
    w.corners = parseCorners(L.get({"window.roundCorners"}).value_or(""));
    w.cornerRadius = L.integer({"window.roundCorners.radius"}, kCornerRadius, 0, 100);

    // --- menu ----------------------------------------------------------------
    MenuTheme &m = menu;
    L.texture(m.title, {"menu.title"}, "flat solid", grey, grey);
    L.texture(m.frame, {"menu.frame"}, "flat solid", grey, grey);
    L.texture(m.hilite, {"menu.hilite"}, "flat solid", white, white);
    m.corners = parseCorners(L.get({"menu.roundCorners"}).value_or(""));
    m.cornerRadius = L.integer({"menu.roundCorners.radius"}, kCornerRadius, 0, 100);
    m.titleText.font = L.font({"menu.title.font"}, "sans-9:bold");
    m.titleText.color = L.color({"menu.title.textColor"}, white);
    m.titleText.justify = L.justify({"menu.title.justify"}, Justify::Left);
    m.frameText.font = L.font({"menu.frame.font"}, "sans-9");
    m.frameText.color = L.color({"menu.frame.textColor"}, black);
    m.frameText.justify = L.justify({"menu.frame.justify"}, Justify::Left);
    m.hiliteText.font = L.font({"menu.hilite.font", "menu.frame.font"}, "sans-9");
    m.hiliteText.color = L.color({"menu.hilite.textColor"}, black);
    m.hiliteText.justify = L.justify({"menu.hilite.justify", "menu.frame.justify"}, m.frameText.justify);
    m.disableColor = L.color({"menu.frame.disableColor"}, grey);
    m.borderWidth = L.integer({"menu.borderWidth", "borderWidth"}, 1, 0, 50);
    m.borderColor = L.color({"menu.borderColor", "borderColor"}, black);
    m.bevelWidth = L.integer({"menu.bevelWidth", "bevelWidth"}, 1, 0, 20);
    m.itemHeight = L.integer({"menu.itemHeight"}, 0, 0, 200);
    m.titleHeight = L.integer({"menu.titleHeight"}, 0, 0, 200);
    {
        std::string b = toLower(L.get({"menu.bullet"}).value_or("empty"));
        m.bullet = b == "square" ? MenuTheme::Bullet::Square
                 : b == "triangle" ? MenuTheme::Bullet::Triangle
                 : b == "diamond" ? MenuTheme::Bullet::Diamond
                 : MenuTheme::Bullet::Empty;
        m.bulletLeft = toLower(L.get({"menu.bullet.position"}).value_or("right")) == "left";
    }
    m.submenuPm = L.pixmap({"menu.submenu.pixmap"});
    m.selectedPm = L.pixmap({"menu.selected.pixmap"});
    m.unselectedPm = L.pixmap({"menu.unselected.pixmap"});

    // --- toolbar -------------------------------------------------------------
    ToolbarTheme &t = toolbar;
    L.texture(t.toolbar, {"toolbar"}, "flat solid", grey, grey);
    t.borderWidth = L.integer({"toolbar.borderWidth", "borderWidth"}, 0, 0, 50);
    t.borderColor = L.color({"toolbar.borderColor", "borderColor"}, black);
    t.bevelWidth = L.integer({"toolbar.bevelWidth", "bevelWidth"}, 1, 0, 20);
    t.height = L.integer({"toolbar.height"}, 0, 0, 200);
    t.shaped = toBool(L.get({"toolbar.shaped"}).value_or("false"));
    auto tc = L.get({"toolbar.roundCorners"});
    t.cornersSet = tc.has_value();
    t.corners = parseCorners(tc.value_or(""));
    t.cornerRadius = L.integer({"toolbar.roundCorners.radius"}, kCornerRadius, 0, 100);
    L.texture(t.workspace, {"toolbar.workspace", "toolbar.label"}, "parentrelative", grey, grey);
    L.texture(t.clock, {"toolbar.clock"}, "parentrelative", grey, grey);
    L.texture(t.button, {"toolbar.button"}, "parentrelative", grey, grey);
    L.texture(t.buttonPressed, {"toolbar.button.pressed"}, "flat solid sunken", grey, grey);
    t.buttonPic = L.color({"toolbar.button.picColor"}, white);
    Font tbfont = L.font({"toolbar.font"}, "sans-9");
    Justify tbjust = L.justify({"toolbar.justify"}, Justify::Center);
    t.workspaceText.font = L.font({"toolbar.workspace.font", "toolbar.label.font", "toolbar.font"}, tbfont.spec());
    t.workspaceText.color = L.color({"toolbar.workspace.textColor", "toolbar.label.textColor"}, white);
    t.workspaceText.justify = L.justify({"toolbar.workspace.justify", "toolbar.justify"}, tbjust);
    t.clockText.font = L.font({"toolbar.clock.font", "toolbar.font"}, tbfont.spec());
    t.clockText.color = L.color({"toolbar.clock.textColor"}, white);
    t.clockText.justify = L.justify({"toolbar.clock.justify", "toolbar.justify"}, tbjust);
    // like fluxbox' ButtonTheme for toolbar.button, which falls back to the clock's
    t.buttonText.font = L.font({"toolbar.button.font", "toolbar.clock.font", "toolbar.font"}, tbfont.spec());
    t.buttonText.color = L.color({"toolbar.button.textColor", "toolbar.button.picColor", "toolbar.clock.textColor"}, white);
    t.buttonText.justify = L.justify({"toolbar.button.justify", "toolbar.justify"}, tbjust);

    L.texture(t.iconFocused, {"toolbar.iconbar.focused", "toolbar.windowLabel"}, "parentrelative", grey, grey);
    L.texture(t.iconUnfocused, {"toolbar.iconbar.unfocused", "toolbar.windowLabel"}, "parentrelative", grey, grey);
    L.texture(t.iconEmpty, {"toolbar.iconbar.empty", "toolbar.iconbar.unfocused", "toolbar.windowLabel"},
              "parentrelative", grey, grey);
    t.iconFocusedText.font = L.font({"toolbar.iconbar.focused.font", "toolbar.font", "window.font"}, tbfont.spec());
    t.iconFocusedText.color = L.color({"toolbar.iconbar.focused.textColor", "toolbar.windowLabel.textColor"}, white);
    t.iconFocusedText.justify = L.justify({"toolbar.iconbar.focused.justify", "toolbar.justify", "window.justify"}, tbjust);
    t.iconUnfocusedText.font = L.font({"toolbar.iconbar.unfocused.font", "toolbar.font", "window.font"}, tbfont.spec());
    t.iconUnfocusedText.color = L.color({"toolbar.iconbar.unfocused.textColor", "toolbar.windowLabel.textColor"}, white);
    t.iconUnfocusedText.justify = L.justify({"toolbar.iconbar.unfocused.justify", "toolbar.justify", "window.justify"}, tbjust);
    t.iconBorderWidth = L.integer({"toolbar.iconbar.focused.borderWidth", "toolbar.iconbar.borderWidth"}, 0, 0, 20);
    t.iconBorderColor = L.color({"toolbar.iconbar.focused.borderColor", "toolbar.iconbar.borderColor", "borderColor"}, black);

    // --- slit ----------------------------------------------------------------
    SlitTheme &sl = slit;
    if (m_db.get("slit"))
        L.texture(sl.texture, {"slit"}, "flat solid", grey, grey);
    else
        sl.texture = t.toolbar;
    sl.borderWidth = L.integer({"slit.borderWidth", "borderWidth"}, 0, 0, 50);
    sl.borderColor = L.color({"slit.borderColor", "borderColor"}, black);
    sl.bevelWidth = L.integer({"slit.bevelWidth", "bevelWidth"}, 0, 0, 20);
    sl.shaped = toBool(L.get({"slit.shaped"}).value_or("false"));
    auto sc = L.get({"slit.roundCorners"});
    sl.cornersSet = sc.has_value();
    sl.corners = parseCorners(sc.value_or(""));
    sl.cornerRadius = L.integer({"slit.roundCorners.radius"}, kCornerRadius, 0, 100);

    // --- background ----------------------------------------------------------
    BackgroundTheme &bg = background;
    bg = BackgroundTheme{};
    if (auto d = m_db.get("background")) {
        bg.present = true;
        bg.none = toLower(trim(*d)) == "none";
        if (!bg.none) {
            bg.texture.load(m_db, "background", m_dir);
            std::string ld = toLower(*d);
            for (const char *mode : {"tiled", "centered", "aspect", "fullscreen", "random"})
                if (ld.find(mode) != std::string::npos)
                    bg.mode = mode;
            bg.pixmap = L.pixmap({"background.pixmap"});
        }
    }
}

} // namespace fbwl
