// Client.hh - a single application surface (one tab of a fluxbox window).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "Image.hh"
#include "Listener.hh"
#include "wlr.hh"

#include <map>
#include <string>
#include <sys/types.h>
#include <vector>

namespace fbwl {

class Server;
class Window;
class Unmanaged;

struct SizeHints {
    int minW = 1, minH = 1;
    int maxW = 0, maxH = 0; // 0 = unlimited
    int incW = 1, incH = 1;
    int baseW = 0, baseH = 0;
    bool hasPosition = false; // client requested a position (X11 USPosition/PPosition)
    int x = 0, y = 0;
};

class Client {
public:
    explicit Client(Server &s);
    virtual ~Client();
    Client(const Client &) = delete;
    Client &operator=(const Client &) = delete;

    enum class Kind { Xdg, Xwayland };
    virtual Kind kind() const = 0;

    Server &server;
    Window *window = nullptr;
    wlr_scene_tree *tree = nullptr; // content tree, child of window's content tree
    bool mapped = false;
    bool initialMapDone = false;
    // the size of its own window before it became a tab of another (0: it
    // had none): it gets that size back when it is detached
    int ownW = 0, ownH = 0;
    uint64_t creationOrder = 0;

    virtual wlr_surface *surface() const = 0;
    virtual std::string title() const = 0;
    virtual std::string appId() const = 0;        // xdg app_id, X11 WM_CLASS class
    virtual std::string instanceName() const = 0; // X11 WM_CLASS instance, xdg app_id
    virtual std::string className() const = 0;
    virtual std::string role() const { return {}; }
    virtual pid_t pid() const = 0;
    virtual uint32_t x11Window() const { return 0; } // its X11 window id, 0: a Wayland window

    // Size of the client content (window geometry).
    virtual int width() const = 0;
    virtual int height() const = 0;
    // Configure the client for content at layout position (lx, ly) of size w x h.
    virtual void configure(int lx, int ly, int w, int h) = 0;
    // Position of the content tree relative to the window content area
    // (compensates for xdg geometry offsets / client side shadows).
    virtual void contentOffset(int &dx, int &dy) const { dx = dy = 0; }
    // show only the window part (not a client drawn shadow) inside our frame
    virtual void clipToGeometry(bool on) {}
    // the tree with its own surfaces (the toplevel and its subsurfaces, not
    // its popups): what round window corners cut
    virtual wlr_scene_tree *surfacesTree() const { return tree; }
    virtual void scaleChanged() {} // Server::xScale changed
    virtual void updateShownSize() {} // X11: the size its buffer is shown at

    virtual void setActivated(bool on) = 0;
    virtual void setMaximized(bool horz, bool vert) {}
    virtual void setFullscreen(bool on) {}
    virtual void setMinimized(bool on) {}
    virtual void setResizing(bool on) {}
    virtual void setTiled(uint32_t edges) {}
    virtual void sendClose() = 0;
    void kill();

    virtual SizeHints sizeHints() const = 0;
    // its parent window: the one the program names (ownParent), else the
    // one the apps file's [Parent] {focused} gave it when it was mapped
    Client *transientFor() const { return ownParent() ? ownParent() : ruleParent; }
    virtual Client *ownParent() const = 0;
    // [Parent] {focused}: for a program that shows a dialog without naming
    // its parent (Firefox's second Primary Password dialog); cleared when
    // it is unmapped or that parent is gone
    Client *ruleParent = nullptr;
    virtual bool isDialog() const { return false; }
    // a modal dialog of its parent (transientFor): the parent's focus goes to it
    virtual bool isModal() const { return false; }
    // its window got the focus after wanting attention (X11: drop _NET_WM_STATE_DEMANDS_ATTENTION)
    virtual void attentionNoticed() {}
    virtual bool wantsAttention() const { return false; } // X11: urgent when it is shown
    // sizes it was sent (configures) that it has not answered yet: its
    // pictures until then are old ones (Wayland; X11 clients do not choose)
    virtual bool configurePending() const { return false; }
    // also answered and not drawn yet: the picture at the size it answered
    // has not come (a program may answer and draw in two steps, foot does);
    // what a test waits for for a shown tab (_windows configuring=)
    virtual bool configureNotDrawn() const { return configurePending(); }
    virtual bool isSplash() const { return false; }
    virtual bool isDock() const { return false; }
    // an X11 dock app (starts withdrawn, like gkrellm -w): for the slit
    virtual bool isDockApp() const { return false; }
    virtual bool wantsDecorations() const { return true; }
    virtual bool skipTaskbar() const { return false; }
    // Called when the client requests to be activated
    virtual bool acceptsFocus() const { return true; }

    // Set by the window manager; true while this client is the visible tab.
    void setVisible(bool on);
    bool visible() const { return m_visible; }

    // fluxbox identity for the apps file / patterns
    std::string displayTitle() const;

    // The window icon, px x px (or smaller, keeping its aspect), owned by
    // the client; nullptr when there is none. From the client (an icon
    // name or images: xdg-toplevel-icon, _NET_WM_ICON), else the icon
    // theme by app id (Server::iconTheme). Cached for each size.
    cairo_surface_t *icon(int px);
    // where the icon comes from, for the _windows query: "name:<name>",
    // "pixmap:16x16,32x32", "theme:<file>" or "none"
    std::string iconSource();
    // the client set (or removed: both empty) its icon
    void setIcon(std::string name, std::vector<SurfacePtr> images);

protected:
    // call from subclass when the surface is mapped/unmapped/committed
    void handleMap();
    void handleUnmap();
    void handleCommit();
    void handleTitleChange();
    void handleRequestMove();
    void handleRequestResize(uint32_t edges);
    void handleRequestMaximize(bool horz, bool vert, bool toggle_ok);
    void handleRequestFullscreen(bool on);
    void handleRequestMinimize(bool on);
    void handleRequestActivate();
    void handleDestroy();

private:
    bool m_visible = true;
    std::string m_iconName;
    std::vector<SurfacePtr> m_iconImages;
    std::map<int, SurfacePtr> m_iconCache; // by size, nullptr: none found
    std::string m_iconKey;                 // what the cache was made for
};

Client *createXdgClient(Server &s, wlr_xdg_toplevel *t);
Client *createXwaylandClient(Server &s, wlr_xwayland_surface *xs);
void createXdgPopup(Server &s, wlr_xdg_popup *p, wlr_scene_tree *parent_tree);
void setXdgDecoration(Client *c, wlr_xdg_toplevel_decoration_v1 *d);
void xwaylandScaleChanged(Unmanaged *u);

} // namespace fbwl
