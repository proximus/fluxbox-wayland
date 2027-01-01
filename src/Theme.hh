// Theme.hh - the style (window, menu, toolbar, background) of fluxbox.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "Color.hh"
#include "Font.hh"
#include "ResourceDB.hh"
#include "Texture.hh"

#include <string>

namespace fbwl {

struct TextStyle {
    Font font;
    Color color = Color::rgb(0, 0, 0);
    Justify justify = Justify::Left;
};

struct WindowFocusTheme {
    Texture title, label, button, handle, grip;
    Color labelText = Color::rgb(255, 255, 255);
    Color buttonPic = Color::rgb(255, 255, 255);
    Color frameColor = Color::rgb(0, 0, 0);
    Color borderColor = Color::rgb(0, 0, 0);
    int borderWidth = 1;
    // optional button pixmaps (absolute paths, may be empty)
    std::string closePm, maximizePm, iconifyPm, shadePm, unshadePm, stickPm, stuckPm, menuiconPm;
};

struct WindowTheme {
    WindowFocusTheme focus, unfocus;
    Texture labelActive; // active tab of an unfocused window / focused tabs
    Color labelActiveText = Color::rgb(255, 255, 255);
    Texture buttonPressed;
    Font font;
    Justify justify = Justify::Left;
    int titleHeight = 0;
    int bevelWidth = 1;
    int handleWidth = 4;
    // the line between two tabs in the titlebar (window.tab.border.width,
    // window.tab.border.color; without a colour the window's border colour)
    int tabBorderWidth = 1;
    bool tabBorderColorSet = false;
    Color tabBorderColor = Color::rgb(0, 0, 0);
    unsigned corners = 0; // window.roundCorners (Corner bits)
    int cornerRadius = 8;  // window.roundCorners.radius
    int effectiveTitleHeight() const;
    int buttonSize() const { return effectiveTitleHeight() - 2 * bevelWidth; }
};

struct MenuTheme {
    Texture title, frame, hilite;
    TextStyle titleText, frameText, hiliteText;
    Color disableColor = Color::rgb(128, 128, 128);
    Color borderColor = Color::rgb(0, 0, 0);
    int borderWidth = 1;
    int bevelWidth = 1;
    unsigned corners = 0; // menu.roundCorners (Corner bits)
    int cornerRadius = 8;  // menu.roundCorners.radius
    int itemHeight = 0;  // 0 = from font
    int titleHeight = 0; // 0 = from font
    enum class Bullet { Empty, Square, Triangle, Diamond } bullet = Bullet::Empty;
    bool bulletLeft = false;
    std::string submenuPm, selectedPm, unselectedPm;
    int effectiveItemHeight() const;
    int effectiveTitleHeight() const;
};

struct ToolbarTheme {
    Texture toolbar;
    Color borderColor = Color::rgb(0, 0, 0);
    int borderWidth = 0;
    int bevelWidth = 1;
    int height = 0;
    // toolbar.roundCorners (fluxbox-wayland): which corners are round, as the
    // toolbar is on the screen (set: it wins over shaped); .radius for
    // these and shaped's
    bool cornersSet = false;
    unsigned corners = 0;
    int cornerRadius = 8;
    bool shaped = false;

    Texture workspace, clock, button, buttonPressed;
    TextStyle workspaceText, clockText;
    TextStyle buttonText; // the button.<name> tools' labels
    Color buttonPic = Color::rgb(255, 255, 255);

    Texture iconFocused, iconUnfocused, iconEmpty;
    TextStyle iconFocusedText, iconUnfocusedText;
    int iconBorderWidth = 0;
    Color iconBorderColor = Color::rgb(0, 0, 0);

    int effectiveHeight() const;
};

struct SlitTheme {
    Texture texture; // "slit" (the toolbar's when the style has none, like fluxbox)
    Color borderColor = Color::rgb(0, 0, 0);
    int borderWidth = 0;
    int bevelWidth = 0;
    // slit.shaped (fluxbox-wayland): round corners away from the screen's
    // edges, like the toolbar's; slit.roundCorners: which ones, as the slit
    // is on the screen (set: it wins over shaped); .radius for both
    bool shaped = false;
    bool cornersSet = false;
    unsigned corners = 0;
    int cornerRadius = 8;
};

struct BackgroundTheme {
    Texture texture;
    bool none = false;   // "background: none" - leave background alone
    bool present = false;
    std::string pixmap;  // background.pixmap
    std::string mode;    // tiled/fullscreen/centered/aspect
};

class Theme {
public:
    // Loads a style file or style directory (with theme.cfg) and applies the
    // overlay file on top. Returns false if the style could not be read; the
    // built-in default style is used in that case.
    bool load(const std::string &style_path, const std::string &overlay_path = {});

    WindowTheme window;
    MenuTheme menu;
    ToolbarTheme toolbar;
    SlitTheme slit;
    BackgroundTheme background;

    const std::string &stylePath() const { return m_path; }
    const ResourceDB &db() const { return m_db; }

    static const char *defaultStyle();

private:
    void apply();
    std::string m_path, m_dir;
    ResourceDB m_db;
};

} // namespace fbwl
