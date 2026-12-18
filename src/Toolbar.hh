// Toolbar.hh - the fluxbox toolbar (workspace name, iconbar, clock, buttons).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "ClientPattern.hh"
#include "SceneImage.hh"
#include "Server.hh"
#include "Tray.hh"

#include <memory>
#include <string>
#include <vector>

namespace fbwl {

class Output;
class Window;

class Toolbar {
public:
    explicit Toolbar(Server &s);
    ~Toolbar();

    void reconfigure();          // config/theme change
    void update();               // re-render contents
    void updateClock();          // called every second
    void arrange();              // position on its output, reserve space
    void toggleVisible();
    void toggleAbove();
    bool visible() const { return m_visible; }

    // reserved area (strut) on its output, 0 when maxOver or hidden
    Output *output() const { return m_output; }
    int strutTop() const { return m_strutTop; }
    int strutBottom() const { return m_strutBottom; }

    bool contains(double lx, double ly) const;
    // Mouse handling; returns true if consumed.
    bool button(double lx, double ly, int button, bool pressed);
    void motion(double lx, double ly);
    void leave();
    Window *windowAt(double lx, double ly) const; // iconbar button under the pointer
    Tray::Item *trayItemAt(double lx, double ly) const; // system tray icon under the pointer
    std::string describeTrayIcons() const;               // for the _trayicons query

    NodeTag tag;
    wlr_scene_tree *tree = nullptr;

private:
    enum class ToolType { PrevWorkspace, WorkspaceName, NextWorkspace, Iconbar, SystemTray,
                          PrevWindow, NextWindow, Clock, Button };
    struct Tool {
        ToolType type;
        std::string name; // for custom buttons
        int x = 0, w = 0;
    };
    struct Icon {
        Window *win;
        int x, w;
    };
    void layoutTools();
    void render();
    std::vector<Window *> iconWindows() const;
    int toolAt(double lx) const;
    std::string clockText() const;
    void setHidden(bool hidden);

    Server &m_server;
    std::unique_ptr<SceneImage> m_image;
    std::vector<Tool> m_tools;
    std::vector<Icon> m_icons;
    Output *m_output = nullptr;
    int m_x = 0, m_y = 0, m_w = 0, m_h = 0;
    int m_strutTop = 0, m_strutBottom = 0;
    bool m_visible = true;
    bool m_autoHide = false;
    bool m_hidden = false; // auto hidden
    bool m_top = false;    // placement at the top of the screen
    int m_pressedTool = -1;
    ClientPattern m_iconPattern;
    std::string m_lastClock;
    wl_event_source *m_hideTimer = nullptr;
};

} // namespace fbwl
