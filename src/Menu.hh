// Menu.hh - fluxbox menus (root menu, window menu, workspace menu, ...).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "Commands.hh"
#include "SceneImage.hh"
#include "Server.hh"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace fbwl {

class Menu;
class Window;

struct MenuItem {
    enum class Kind { Normal, Submenu, Separator, Nop };
    Kind kind = Kind::Normal;
    std::string label;
    std::string icon;
    // an icon image instead of a file (a window's icon), not owned
    std::function<cairo_surface_t *(int px)> iconImage;
    std::unique_ptr<Command> command;
    std::function<void(Server &, CmdContext &)> action;
    std::unique_ptr<Menu> submenu;
    std::function<bool()> selected; // shows a check mark when true
    bool enabled = true;
    bool closeOnActivate = true;
};

class Menu {
public:
    Menu(Server &s, std::string title);
    ~Menu();

    Server &server;
    std::string title;
    bool showTitle = true;
    std::vector<std::unique_ptr<MenuItem>> items;
    // When set, called each time before the menu is shown to rebuild items.
    std::function<void(Menu &)> populate;
    Window *targetWindow = nullptr;
    Menu *parent = nullptr;
    Menu *openSubmenu = nullptr;
    int selected = -1;
    int x = 0, y = 0, width = 0, height = 0;
    NodeTag tag;

    MenuItem &addCommand(const std::string &label, const std::string &cmd, const std::string &icon = {});
    MenuItem &addAction(const std::string &label, std::function<void(Server &, CmdContext &)> fn);
    MenuItem &addSubmenu(const std::string &label, std::unique_ptr<Menu> sub, const std::string &icon = {});
    void addSeparator();
    MenuItem &addNop(const std::string &label);
    void clear() { items.clear(); }

    void show(int x, int y, Menu *parent = nullptr);
    void hide(); // hides this menu and its open submenus
    bool visible() const { return m_visible; }
    void render();

    // -1 = nothing, -2 = title
    int itemAt(double lx, double ly) const;
    bool contains(double lx, double ly) const;
    Menu *menuAt(double lx, double ly); // this or an open submenu

    void select(int index, bool open_submenu_now);
    void activate(int index, bool from_keyboard);
    bool handleKey(uint32_t keysym); // keyboard navigation, true if consumed
    void openSelectedSubmenu(bool select_first);
    void scheduleSubmenu();

private:
    void layout();
    int rowsPerColumn() const;
    void itemRect(int index, int &ix, int &iy) const;
    bool selectable(int index) const;
    void moveSelection(int dir);

    wlr_scene_tree *m_tree = nullptr;
    std::unique_ptr<SceneImage> m_image;
    bool m_visible = false;
    int m_itemH = 0, m_titleH = 0, m_colW = 0, m_columns = 1, m_rows = 0;
    wl_event_source *m_subTimer = nullptr;
};

// Builders (MenuParser.cc)
std::unique_ptr<Menu> buildMenuFromFile(Server &s, const std::string &path);
std::unique_ptr<Menu> buildWindowMenu(Server &s, const std::string &path);
std::unique_ptr<Menu> buildWorkspaceMenu(Server &s);
std::unique_ptr<Menu> buildClientMenu(Server &s, const std::string &pattern);
std::unique_ptr<Menu> buildSlitMenu(Server &s);
std::unique_ptr<Menu> buildToolbarMenu(Server &s); // right click on the toolbar, Configuration > Toolbar

} // namespace fbwl
