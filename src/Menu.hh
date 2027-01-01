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
    // a number (fluxbox' IntMenuItem): shown as "intLabel: value"; the
    // wheel over it, or Left/Right while it is selected, changes it by
    // intStep within intMin..intMax
    std::function<int()> intGet;
    std::function<void(Server &, int)> intSet;
    int intMin = 0, intMax = 0, intStep = 1;
    std::string intLabel;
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
    uint32_t m_lastIntClick = 0; // time of the last click on a number item
    bool m_intClicked = false;
    int x = 0, y = 0, width = 0, height = 0;
    NodeTag tag;

    MenuItem &addCommand(const std::string &label, const std::string &cmd, const std::string &icon = {});
    MenuItem &addAction(const std::string &label, std::function<void(Server &, CmdContext &)> fn);
    MenuItem &addSubmenu(const std::string &label, std::unique_ptr<Menu> sub, const std::string &icon = {});
    void addSeparator();
    MenuItem &addNop(const std::string &label);
    MenuItem &addInt(const std::string &label, int min, int max, int step, std::function<int()> get,
                     std::function<void(Server &, int)> set);
    // a number item changed by delta steps; false when it is none
    bool adjustInt(int index, int delta);
    // the wheel (steps, negative up) over a number item of this menu: it
    // changes, up is more; false when the pointer is not on one
    bool scrollAt(double lx, double ly, int steps);
    // a click on a number item (fluxbox' IntMenuItem::click): the left
    // button less, the right more, clicks within 200 ms 5 steps; false
    // when it is none
    bool clickInt(int index, int button, uint32_t timeMs);
    // the middle of the first item whose label starts with `prefix`, in
    // layout coordinates (tests: _menuitem)
    bool itemCenter(const std::string &prefix, int &cx, int &cy) const;
    void clear() { items.clear(); }

    void show(int x, int y, Menu *parent = nullptr);
    // laid out and drawn again in the current style (a new style chosen
    // while it is open), where it is; its open submenus with it
    void restyle();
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
    // laid out at sx,sy and kept on the monitor (p: the menu it opens from)
    void place(int sx, int sy, Menu *p);
    void restyleAt(int sx, int sy, Menu *p);
    // where the submenu of item `index` opens: right of this menu, its first
    // item at the item's height
    void submenuPosition(int index, const Menu &sub, int &sx, int &sy) const;
    int rowsPerColumn() const;
    void itemRect(int index, int &ix, int &iy) const;
    // round corners (menu.roundCorners) leave room: how much later a row's
    // (or the title's) content starts and earlier it ends, r the radius
    void rowInsets(int ix, int iy, int h, double r, int &left, int &right) const;
    // the same for all rows (the largest any needs), so they stay aligned
    void itemInsets(double r, int &left, int &right) const;
    double cornerRadiusNow() const;
    int textGap() const;
    bool selectable(int index) const;
    void moveSelection(int dir);

    wlr_scene_tree *m_tree = nullptr;
    std::unique_ptr<SceneImage> m_image;
    bool m_visible = false;
    int m_itemH = 0, m_titleH = 0, m_colW = 0, m_columns = 1, m_rows = 0;
    wl_event_source *m_subTimer = nullptr;
};

// Builders (MenuParser.cc)
// `files`: the files read ([include] too), for reading them again when one changes
std::unique_ptr<Menu> buildMenuFromFile(Server &s, const std::string &path, std::vector<std::string> *files = nullptr);
std::unique_ptr<Menu> buildWindowMenu(Server &s, const std::string &path, std::vector<std::string> *files = nullptr);
std::unique_ptr<Menu> buildWorkspaceMenu(Server &s);
std::unique_ptr<Menu> buildClientMenu(Server &s, const std::string &pattern);
std::unique_ptr<Menu> buildSlitMenu(Server &s);
std::unique_ptr<Menu> buildToolbarMenu(Server &s); // right click on the toolbar, Configuration > Toolbar
std::unique_ptr<Menu> buildKeyboardLayoutMenu(Server &s); // a click on the keyboard layout button
std::unique_ptr<Menu> buildVolumeMenu(Server &s);         // a right click on the volume tool

} // namespace fbwl
