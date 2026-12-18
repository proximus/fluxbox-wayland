// Tray.hh - the system tray: a StatusNotifierWatcher and host on the D-Bus
// session bus (the protocol of KDE, Ayatana/AppIndicator, Qt, Electron, ...).
// The items are shown by the toolbar's systemtray tool; their menus
// (com.canonical.dbusmenu) become fluxbox menus.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "Image.hh"
#include "wlr.hh"

#include <cairo.h>
#include <memory>
#include <string>
#include <vector>

struct sd_bus;
struct sd_bus_slot;
struct sd_bus_message;

namespace fbwl {

class Server;
class Menu;

class Tray {
public:
    explicit Tray(Server &s);
    ~Tray();
    Tray(const Tray &) = delete;
    Tray &operator=(const Tray &) = delete;

    bool connected() const { return m_bus != nullptr; }

    struct Item {
        Item() = default;
        ~Item(); // drops its signal matches and pending call
        Item(const Item &) = delete;
        Item &operator=(const Item &) = delete;
        std::string key;     // "<bus name><object path>"
        std::string service; // the unique bus name of the application
        std::string path;    // its object path
        std::string id, title, status = "Active", iconName, attentionIconName, iconThemePath, menuPath;
        bool itemIsMenu = false;
        SurfacePtr pixmap, attentionPixmap; // IconPixmap / AttentionIconPixmap
        bool ready = false;  // properties read at least once
        bool dirty = false;  // a change signal came while a read was pending
        sd_bus_slot *getAll = nullptr;
        std::vector<sd_bus_slot *> slots; // signal matches and pending calls
        // drawn icon, cached by size
        SurfacePtr icon;
        int iconSize = 0;
        std::string iconFrom;
    };

    // the items shown in the toolbar (Passive ones are hidden), in order
    std::vector<Item *> visibleItems() const;
    // a surface of about px x px pixels (not owned), or nullptr; symbolic
    // icons (monochrome) are drawn in the colour rgb (the toolbar's text)
    cairo_surface_t *iconFor(Item &it, int px, const double rgb[3]);

    // toolbar input: button 1 activates (or opens the menu), 2 is the
    // secondary action, 3 the menu; x, y in layout coordinates
    void click(Item &it, int button, int x, int y);
    void scroll(Item &it, int delta, bool horizontal);

    // called by the dbusmenu menu items
    void menuEvent(const std::string &service, const std::string &path, int id);

    std::string describe() const; // for the _tray query

private:
    friend struct TrayCallbacks;
    void process();         // let sd-bus work, then wait for what it needs
    void updateEvents();
    void flush();           // process soon (after queueing messages)
    void addItem(const std::string &service, const std::string &path);
    void addRegistered(const std::string &what, const char *sender);
    void removeRegistered(const std::string &what);
    void removeItem(const std::string &key);
    void removeItemsOf(const std::string &owner);
    void refresh(Item &it); // read all properties again
    void parseProperties(Item &it, sd_bus_message *m);
    void changed();         // tell the toolbar
    void openMenu(Item &it, int x, int y);
    void showLayout(Item &it, sd_bus_message *m, int x, int y);
    void call(Item &it, const char *method, int x, int y, bool menu_on_error);
    Item *findItem(const std::string &key);
    std::string iconTheme() const;
    // watcher
    int handleWatcher(sd_bus_message *m);
    void emitWatcher(const char *signal, const std::string *arg);
    void useExternalWatcher(); // another program is the watcher: be a host

    Server &m_server;
    sd_bus *m_bus = nullptr;
    bool m_watcher = false; // we own org.kde.StatusNotifierWatcher
    wl_event_source *m_fdSource = nullptr, *m_timer = nullptr;
    sd_bus_slot *m_watcherObject = nullptr, *m_nameOwner = nullptr, *m_extWatcher[2] = {};
    std::vector<std::unique_ptr<Item>> m_items;
    mutable std::string m_theme;
    mutable bool m_themeRead = false;
};

} // namespace fbwl
