// Toolbar.hh - the fluxbox toolbar (workspace name, iconbar, clock, buttons).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "Image.hh"

#include "ClientPattern.hh"
#include "SceneImage.hh"
#include "Server.hh"
#include "Tray.hh"

#include <memory>
#include <string>
#include <vector>

namespace fbwl {

class Command;
class Output;
class Window;

class Toolbar {
public:
    explicit Toolbar(Server &s);
    ~Toolbar();

    void reconfigure();          // config/theme change
    void update();               // re-render contents
    void updateEachSecond();     // the clock and fps tools, called on every whole second
    std::string fpsText() const; // the fps tool's text ("" without one)
    // the volume tool: its text and icon name ("" without one), where it is
    // (toolbar coordinates); the volume or a mute changed (Audio)
    std::string volumeText() const;
    std::string volumeIconName() const;
    bool volumeToolBox(int &x, int &w) const;
    void drawPending(); // the drawing asked for (Server::drawPendingUi)
    uint64_t draws() const { return m_draws; } // _toolbar: how often it was drawn
    void volumeChanged();
    // the wheel (steps, negative up) over the toolbar: true when a tool takes it
    bool scrollAt(double lx, double ly, int steps);
    void arrange();              // position on its output, reserve space
    void toggleVisible();
    void toggleAbove();
    bool visible() const { return m_visible; }

    // reserved area (strut) on its output, 0 when maxOver or hidden
    Output *output() const { return m_output; }
    int strutTop() const { return m_strutTop; }
    int strutBottom() const { return m_strutBottom; }
    int strutLeft() const { return m_strutLeft; }
    int strutRight() const { return m_strutRight; }
    // at the left or right edge (toolbar.placement LeftTop ... RightBottom)
    bool vertical() const { return m_edge == Edge::Left || m_edge == Edge::Right; }
    // its round corners on the screen (Corner bits)
    unsigned roundCorners() const { return m_corners; }
    // _toolbar: the tools, each "name@x+w" (x along the toolbar)
    std::string describeTools() const;
    // the clock's text as last drawn, and whether it did not fit ("...")
    const std::string &clockShown() const { return m_lastClock; }
    bool clockCut() const { return m_clockCut; }

    bool contains(double lx, double ly) const;
    // Mouse handling; returns true if consumed.
    bool button(double lx, double ly, int button, bool pressed);
    void motion(double lx, double ly);
    void leave();
    Window *windowAt(double lx, double ly) const; // iconbar button under the pointer
    Client *clientAt(double lx, double ly) const; // its client (the tab, without {groups})
    // the iconbar button under the pointer if its label is cut off: what it is and all of it
    bool tooltipAt(double lx, double ly, const void *&key, std::string &text) const;
    std::string describeIconbar() const;          // for the _iconbar query
    // windows on other workspaces that want attention (the workspace name
    // flashes, their iconbar buttons show on every workspace)
    std::vector<Window *> attentionElsewhere() const;
    bool workspaceFlashOn() const; // the workspace name in the focused look now
    Tray::Item *trayItemAt(double lx, double ly) const; // system tray icon under the pointer
    std::string describeTrayIcons() const;               // for the _trayicons query

    // Dimming (OLED): darker after toolbar.dimAfter seconds without the
    // pointer over it, back when it comes. 0 = as usual, 1 = black.
    double dim() const { return m_dim; }
    double dimTarget() const { return m_dimTo; }
    wlr_box box() const; // layout position and size, borders included
    // toolbar.autoRaise: in the AboveDock layer while the pointer is on it
    bool raised() const { return m_raised; }
    // the style's height without the bevel (toolbar.height 0)
    int styleHeight() const;

    NodeTag tag;
    wlr_scene_tree *tree = nullptr;

private:
    enum class ToolType { PrevWorkspace, WorkspaceName, NextWorkspace, Iconbar, SystemTray,
                          PrevWindow, NextWindow, Clock, KeyboardLayout, Fps, Volume, Button, Spacer };
    struct Tool {
        ToolType type;
        std::string name; // as in toolbar.tools, lower case
        int x = 0, w = 0; // along the toolbar, inside its border
        // button.<name>: its label and a command for each mouse button
        // (toolbar.button.<name>.label, .commands), like fluxbox'
        std::string label;
        std::vector<std::shared_ptr<Command>> commands;
        int size = 0; // spacer_N: N pixels; 0 (spacer): a share of the room, like the iconbar
    };
    // the edge it is at (toolbar.placement); at the left and right it is
    // laid out along its length as a horizontal one and turned, like
    // fluxbox': the left one reads upwards, the right one downwards
    enum class Edge { Top, Bottom, Left, Right };
    int physW() const; // its size on the screen, borders included
    int physH() const;
    double along(double lx, double ly) const; // where a layout point is along it, inside the border
    // the layout box of a part of it: x, w along it; across, the tools'
    // height (inside the bevel) or, full, all of it
    wlr_box toolRect(int x, int w, bool full = false) const;
    // an iconbar button: a window (iconbar.mode with {groups}) or one of
    // its clients (tabs) each
    struct IconEntry {
        Window *win;
        Client *client;
    };
    struct Icon {
        Window *win = nullptr;
        Client *client = nullptr;
        int x = 0, w = 0;
        bool cut = false;         // its label is cut off (a tooltip shows it all)
        bool focusedLook = false; // the focused button's look (also while it flashes)
        std::string label;
        int textX = 0, textW = 0;               // the label's box
        int iconX = 0, iconY = 0, iconSide = 0; // the window's icon (0: none)
    };
    void layoutTools(); // the tools' places, then layoutIcons
    void layoutIcons(); // the iconbar's buttons (m_icons) from the windows now
    // asks for a drawing: done at most once a frame (drawPending, before an
    // output's frame), so a burst of changes (the volume slider dragged, a
    // pointer event each millisecond) is one drawing
    void render();
    void draw();
    bool m_drawPending = false;
    uint64_t m_draws = 0;
    std::vector<IconEntry> iconEntries() const; // in iconbar order
    std::string attentionText() const;          // the workspace name's tooltip
    std::string iconLabel(const IconEntry &e) const;
    std::vector<Tray::Item *> trayItems() const; // visible, in systray.pinLeft/pinRight order
    int toolAt(double lx, double ly) const;
    std::string clockText() const;
    std::string layoutLabel(uint32_t index) const; // the keyboard layout tool's text: SE, US
    static int keyboardSymbolWidth(int h);
    static void drawKeyboardSymbol(cairo_t *cr, double x, double y, int w, int h, const Color &c);
    void setHidden(bool hidden);
    void armDim();                          // dim after dimAfter from now
    void fadeTo(double dark, int64_t ms);   // smoothly to that darkness
    void fadeStep();
    void applyDim();

    Server &m_server;
    std::unique_ptr<SceneImage> m_image;
    std::vector<Tool> m_tools;
    std::vector<Icon> m_icons;
    Output *m_output = nullptr;
    int m_x = 0, m_y = 0, m_w = 0, m_h = 0;
    int m_strutTop = 0, m_strutBottom = 0, m_strutLeft = 0, m_strutRight = 0;
    bool m_visible = true;
    bool m_autoHide = false;
    bool m_hidden = false; // auto hidden
    Edge m_edge = Edge::Bottom;
    // its round corners on the screen: toolbar.roundCorners, else with
    // toolbar.shaped the ones away from the screen's edges, else none
    unsigned m_corners = 0;
    double cornerRadiusNow() const;
    // the round corners leave room at its ends: how much later the first
    // tool starts and earlier the last one ends (along it)
    void endInsets(int &start, int &end) const;
    int m_pressedTool = -1;
    // the tool and button of the last press: a release there is a click
    int m_downTool = -1, m_downBtn = 0;
    Layer m_layer = Layer::Dock; // toolbar.layer
    bool m_autoRaise = false;    // toolbar.autoRaise
    bool m_raised = false;
    void setRaised(bool above);
    bool m_iconNone = false;     // iconbar.mode none: no buttons
    ClientPattern m_iconPattern;
    bool m_iconGroups = true, m_iconStatic = true; // iconbar.mode {groups} {static}
    std::string m_iconifiedPre = "( ", m_iconifiedPost = " )"; // iconbar.iconifiedPattern around %t
    std::vector<std::string> m_pinLeft, m_pinRight;            // systray.pinLeft/pinRight, lower case
    std::string m_lastClock;
    bool m_clockCut = false; // its text ended in "..." when last drawn
    // the fps tool: the frames its monitor committed per second, counted on
    // every whole second
    int m_fps = 0;
    uint64_t m_fpsFrames = 0;
    uint32_t m_fpsAtMs = 0;
    std::string m_lastFps;
    std::string m_lastVolume; // the text and icon drawn
    SurfacePtr m_volumeIcon;  // loaded for m_volumeIconKey (name, size, colour)
    std::string m_volumeIconKey;
    bool hasTool(ToolType t) const;
    wl_event_source *m_hideTimer = nullptr;
    // dimming: a black rectangle over it, its alpha faded
    wlr_scene_rect *m_dimRect = nullptr;
    wlr_scene_rect *m_inputRect = nullptr; // where it takes the pointer (laid out, not drawn)
    int64_t m_dimAfterMs = 0; // 0: never
    double m_dimLevel = 0.25; // brightness while dimmed
    bool m_pointerInside = false;
    double m_dim = 0, m_dimFrom = 0, m_dimTo = 0;
    int64_t m_fadeStart = 0, m_fadeMs = 0;
    wl_event_source *m_dimTimer = nullptr, *m_fadeTimer = nullptr;
};

} // namespace fbwl
