// Frame.hh - window decorations: border, titlebar with buttons and tabs, handle.
//
// Layout follows fluxbox' FbWinFrame: an outer border, the titlebar
// (buttons and label/tabs, bevelWidth padding), a border line, the client,
// another border line and the handle with its two grips.
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "SceneImage.hh"
#include "wlr.hh"

#include <memory>
#include <string>
#include <vector>

namespace fbwl {

class Window;

enum class FramePart { None, Client, Titlebar, Label, Button, Handle, LeftGrip, RightGrip, Border };
enum class ButtonType { Close, Maximize, Minimize, Shade, Stick, MenuIcon, LHalf, RHalf };

struct FrameHit {
    FramePart part = FramePart::None;
    int tab = -1;     // tab index for Label
    int button = -1;  // index into Frame::buttons for Button
    uint32_t edges = WLR_EDGE_NONE; // for Border/grips: which edges a resize would move
};

std::vector<ButtonType> parseButtons(const std::string &s);

class Frame {
public:
    explicit Frame(Window &w);
    ~Frame();

    // Decoration extents around the client content (logical pixels).
    int left = 0, top = 0, right = 0, bottom = 0;
    int titleHeight = 0, handleHeight = 0, borderWidth = 0;

    void layout(); // recompute extents and node positions; renders if needed
    void render(); // redraw titlebar and handle
    FrameHit hit(double fx, double fy) const; // frame local coordinates

    void setPressedButton(int index);
    int pressedButton() const { return m_pressed; }

    struct ButtonPos {
        ButtonType type;
        int x;
    };
    std::vector<ButtonPos> buttons;
    int buttonSize = 0;
    struct TabPos {
        int x, w;
        bool cut = false; // its title is cut off (a tooltip shows it all)
        std::string text;
    };
    std::vector<TabPos> tabs;
    int labelX = 0, labelW = 0;

    void setButtonLayout(std::vector<ButtonType> left, std::vector<ButtonType> right);

    // Round corners of the client (window.roundCorners; when the server
    // rounds content): the frame's inside, a border's width in and that
    // much less round, in window coordinates, and each corner's radius
    // (top left, top right, bottom right, bottom left; 0 where the curve
    // does not reach the client). False: none.
    bool clientRoundedClip(wlr_box &box, float radius[4]) const;

private:
    void drawTitlebar(cairo_t *cr, int w, int h, double scale);
    void drawHandle(cairo_t *cr, int w, int h, double scale);
    void drawButton(cairo_t *cr, ButtonType t, int x, int y, int size, double scale, bool pressed);
    bool buttonAllowed(ButtonType t) const;
    // the titlebar picture's round corners (window.roundCorners): the top
    // ones, a shaded window's bottom ones too; the radius of the titlebar's
    // and the handle's. A curve stays in its picture, at most as high as it:
    // above the handle and below the titlebar is the client, the program's
    // own picture, which is not cut (with a big radius the bottom corners
    // are less round than the top ones)
    unsigned titleCorners() const;
    unsigned handleCorners() const;
    double frameRadius() const; // the style's, at most half the frame's width and height
    double titleRadius() const;
    double handleRadius() const;
    bool roundsClient() const; // the curve may reach into the client (the server rounds content)
    void layoutCornerPieces(int fw, int fh);

    Window &m_win;
    // the border's left and right side, its top without a titlebar and its
    // bottom without a handle; the titlebar and handle pictures have the
    // border at their ends, with the round corners (window.roundCorners)
    // cut out of them
    wlr_scene_rect *m_sides[4] = {};
    // the border along a round corner where its curve is beyond the
    // titlebar and handle pictures (beside the client), below everything
    // else: top left, top right, bottom right, bottom left
    std::unique_ptr<SceneImage> m_pieces[4];
    bool m_pieceOn[4] = {};
    // the frame colour behind the client, in a tree with the client's
    // rounded clip
    wlr_scene_tree *m_clientBgTree = nullptr;
    wlr_scene_rect *m_clientBg = nullptr;
    std::unique_ptr<SceneImage> m_title, m_handle;
    std::vector<ButtonType> m_left, m_right;
    int m_pressed = -1;
    // what the last render used, to avoid useless redraws
    int m_lastW = -1, m_lastTitleH = -1, m_lastHandleH = -1;
};

} // namespace fbwl
