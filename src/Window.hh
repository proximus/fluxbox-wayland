// Window.hh - a fluxbox window: a frame holding one or more clients (tabs).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "Frame.hh"
#include "Server.hh"
#include "wlr.hh"

#include <memory>
#include <string>
#include <vector>

namespace fbwl {

class Client;

// fluxbox decoration bits (session.screen0.defaultDeco / [Deco])
enum Deco : unsigned {
    DECO_TITLEBAR = 1 << 0,
    DECO_HANDLE = 1 << 1,
    DECO_BORDER = 1 << 2,
    DECO_ICONIFY = 1 << 3,
    DECO_MAXIMIZE = 1 << 4,
    DECO_CLOSE = 1 << 5,
    DECO_MENU = 1 << 6,
    DECO_STICKY = 1 << 7,
    DECO_SHADE = 1 << 8,
    DECO_TAB = 1 << 9,
    DECO_ENABLED = 1 << 10,
    DECO_NORMAL = DECO_TITLEBAR | DECO_HANDLE | DECO_BORDER | DECO_ICONIFY | DECO_MAXIMIZE |
                  DECO_CLOSE | DECO_MENU | DECO_STICKY | DECO_SHADE | DECO_TAB | DECO_ENABLED,
    DECO_NONE = 0,
    DECO_TOOL = DECO_TITLEBAR | DECO_ICONIFY | DECO_CLOSE | DECO_BORDER,
    DECO_TINY = DECO_TITLEBAR | DECO_ICONIFY | DECO_BORDER,
};
unsigned parseDeco(const std::string &s, unsigned def = DECO_NORMAL);

class Window {
public:
    Window(Server &s, Client *first);
    ~Window();
    Window(const Window &) = delete;
    Window &operator=(const Window &) = delete;

    Server &server;
    wlr_scene_tree *tree = nullptr;        // root, child of a layer tree
    wlr_scene_tree *contentTree = nullptr; // holds the clients' trees
    std::unique_ptr<Frame> frame;
    NodeTag tag;
    uint64_t creationOrder = 0;
    uint32_t m_shownAtMs = 0; // when it was mapped (a parent named soon after places it again)
    bool m_mappingFirst = false; // in the constructor: made for a client that maps
    wl_event_source *m_flashTimer = nullptr;
    // a tab that joined is shown once it has drawn at the window's size:
    // until then (or 1.5 s, a client that never answers) the tab active before covers it (the
    // window's background showed for a moment: a blue flash)
    struct { bool on = false; int x = 0, y = 0, w = 0, h = 0; } m_pendingGeom;
    wl_event_source *m_pendingTimer = nullptr;
    void applyPendingGeom();
    Client *m_cover = nullptr;
    wl_event_source *m_coverTimer = nullptr;
    void coverWith(Client *prev);
    void endCover();
    bool m_flashOn = false;
    void flash(); // one step of the flashing

    // --- clients / tabs ------------------------------------------------------
    std::vector<Client *> clients;
    size_t activeIndex = 0;
    Client *active() const { return clients.empty() ? nullptr : clients[activeIndex]; }
    void attachClient(Client *c, bool activate = false, int pos = -1); // pos: before that tab, -1 last
    void moveClientTo(Client *c, int pos); // its tab before tab pos (clients.size(): last)
    void detachClient(Client *c);   // client moves to a new window of its own
    void removeClient(Client *c);   // client is gone (unmapped/destroyed)
    void activateClient(Client *c);
    void activateTab(int index);    // 0 based
    void nextTab(int delta);
    void moveTab(int delta);
    int indexOf(const Client *c) const;

    // --- geometry --------------------------------------------------------------
    // Frame outer position and client content size.
    int x = 0, y = 0, w = 1, h = 1;
    int frameWidth() const;
    // the clients' surfaces with the frame's round corners
    // (Frame::clientRoundedClip), after each frame layout
    void roundClients();
    int frameHeight() const;
    wlr_box frameBox() const { return {x, y, frameWidth(), frameHeight()}; }
    wlr_box contentBox() const;
    void moveResize(int nx, int ny, int nw, int nh);
    // the same once a Wayland client has drawn at the new size (at most
    // 500 ms): the frame does not show its background around the old picture
    // meanwhile (maximizing flashed the window's background)
    void moveResizeWhenDrawn(int nx, int ny, int nw, int nh);
    void move(int nx, int ny) { moveResize(nx, ny, w, h); }
    void resizeClient(int nw, int nh) { moveResize(x, y, nw, nh); }
    void moveResizeFrame(int fx, int fy, int fw, int fh); // outer frame geometry
    void applySizeHints(int &nw, int &nh, bool ignore_increments = false) const;
    void center(const wlr_box &area);
    void clientCommitted(Client *c);
    void ensureOnScreen();

    // --- state -----------------------------------------------------------------
    bool focusedState = false;
    bool minimized = false;
    bool shaded = false;
    bool sticky = false;
    bool maxH = false, maxV = false;
    bool fullscreen = false;
    bool focusHidden = false;  // skip in focus cycling
    bool iconHidden = false;   // hide from the iconbar
    // apps [ContentType]: what it shows (none, photo, video, game), whatever
    // its program says (X11 programs say nothing); empty: what it says
    std::string contentTypeRule;
    // apps [RoundCorners]: its corners and radius where the rule says them
    // (else the style's window.roundCorners, .radius)
    bool roundCornersRuleSet = false;
    unsigned roundCornersRule = 0;
    int roundRadiusRule = -1;
    unsigned roundCorners() const; // the ones that count
    int roundRadius() const;
    int keyboardLayout = -1;         // layoutPerWindow: its layout, -1: not focused yet
    bool urgent = false;             // wants attention: flashes until it has the focus
    unsigned focusProtection = 0;    // FocusProtect bits (apps file, SetFocusProtection)
    int focusNewWindow = -1;         // apps [FocusNewWindow]: 1 yes, 0 no, -1 as focusNewWindows says
    bool ignoreSizeHints = false;    // apps [IgnoreSizeHints]: any size (no increments, min, max)
    bool tabbable = true;            // apps [Tab] {no}: never tabbed with another window
    void setUrgent(bool on);
    bool flashOn() const { return m_flashOn; } // shown in the focused look now (flashing)
    int workspace = 0;
    Layer layer = Layer::Normal;
    Layer layerBeforeFullscreen = Layer::Normal;
    unsigned deco = DECO_NORMAL;
    unsigned savedDeco = 0;
    int focusAlpha = 255, unfocusAlpha = 255;
    bool customAlpha = false; // set by the apps file or SetAlpha: keep it on reconfigure
    wlr_box savedGeom{};   // geometry before maximize/fullscreen
    bool hasSavedGeom = false;
    int savedX = 0, savedY = 0; // for vertical/horizontal restore
    int savedW = 0, savedH = 0;
    std::string titleOverride;
    std::string defaultTitle; // set by SetTitle

    bool isMaximized() const { return maxH && maxV; }
    bool isVisible() const; // mapped on current workspace and not minimized
    bool onWorkspace(int ws) const { return sticky || workspace == ws; }

    void setFocused(bool on);
    void setLayer(Layer l);
    void raise();
    void lower();
    void iconify();
    void deiconify(bool focus = true);
    void toggleMinimize();
    void maximize(bool horz, bool vert); // toggles the requested directions
    void setMaximized(bool horz, bool vert);
    void setFullscreen(bool on);
    void setShaded(bool on);
    void setSticky(bool on);
    void setDeco(unsigned mask);
    void toggleDecor();
    void setWorkspace(int ws);
    void setAlpha(int focus, int unfocus);
    void close();
    void kill();
    void updateVisibility();
    void redraw();         // re-render decorations
    void updateFrame();    // relayout after deco/theme change

    std::string title() const;
    cairo_surface_t *icon(int px) const; // the active client's (Client::icon)
    // with more than one tab always (the tabs are in it; a program without
    // decorations, Steam, would hide the others)
    bool hasTitlebar() const { return ((deco & DECO_TITLEBAR) || clients.size() > 1) && !fullscreen; }
    bool hasHandle() const { return (deco & DECO_HANDLE) && !fullscreen && !shaded; }
    bool hasBorder() const { return (deco & DECO_BORDER) && !fullscreen; }
    bool isTransient() const;
    Window *transientParent() const;
    Window *modalChild() const; // a shown modal dialog of this window (it gets the focus instead)
    void parentChanged();       // its client named a parent after it was shown (xdg-foreign)

    // interactive resize anchoring
    uint32_t resizeEdges = 0;
    int resizeAnchorX = 0, resizeAnchorY = 0;
    uint32_t resizeEndMs = 0; // the resize grab ended (its last size may still come)

    wlr_foreign_toplevel_handle_v1 *foreignHandle = nullptr;
    wlr_ext_foreign_toplevel_handle_v1 *extForeignHandle = nullptr;

private:
    void applyGeometry();
    void configureClients();
    void showActiveClient();
    // a client's tree where it goes in the content (its offset), its
    // surfaces with the frame's round corners
    void placeClient(Client *c);
};

} // namespace fbwl
