// Window.cc - a fluxbox window: a frame holding one or more clients (tabs).
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Window.hh"
#include "Client.hh"
#include "ForeignToplevel.hh"
#include "Output.hh"
#include "Placement.hh"
#include "StringUtil.hh"
#include "Toolbar.hh"
#include "Trace.hh"

#include <algorithm>

namespace fbwl {

unsigned parseDeco(const std::string &s_in, unsigned def) {
    std::string s = toLower(trim(s_in));
    if (s.empty())
        return def;
    if (s == "normal")
        return DECO_NORMAL;
    if (s == "none")
        return DECO_NONE;
    if (s == "border")
        return DECO_BORDER;
    if (s == "tab")
        return DECO_BORDER | DECO_TAB;
    if (s == "tiny")
        return DECO_TINY;
    if (s == "tool")
        return DECO_TOOL;
    if (auto n = toInt(s)) {
        return static_cast<unsigned>(*n);
    }
    if (s.rfind("0x", 0) == 0)
        return static_cast<unsigned>(std::strtoul(s.c_str(), nullptr, 16));
    return def;
}

Window::Window(Server &s, Client *first) : server(s) {
    m_shownAtMs = s.nowMsec();
    static uint64_t counter = 0;
    creationOrder = ++counter;
    tag = {NodeTag::Window, this};
    tree = wlr_scene_tree_create(s.treeFor(Layer::Normal));
    tree->node.data = &tag;
    deco = parseDeco(s.config.scr("defaultDeco", "NORMAL"));
    focusAlpha = s.config.scrInt("window.focus.alpha", 255);
    unfocusAlpha = s.config.scrInt("window.unfocus.alpha", 255);
    frame = std::make_unique<Frame>(*this);
    contentTree = wlr_scene_tree_create(tree);
    contentTree->node.data = &tag;
    if (first) {
        if (!first->wantsDecorations())
            deco = DECO_NONE;
        w = std::max(1, first->width());
        h = std::max(1, first->height());
        m_mappingFirst = true;
        attachClient(first, true);
        m_mappingFirst = false;
    }
}

Window::~Window() {
    if (m_flashTimer)
        wl_event_source_remove(m_flashTimer);
    if (m_pendingTimer)
        wl_event_source_remove(m_pendingTimer);
    if (m_coverTimer)
        wl_event_source_remove(m_coverTimer);
    m_cover = nullptr;
    for (Client *c : clients) {
        if (c->tree)
            wlr_scene_node_reparent(&c->tree->node, server.stagingTree);
        c->window = nullptr;
    }
    clients.clear();
    if (server.foreignToplevels)
        server.foreignToplevels->remove(this);
    frame.reset();
    wlr_scene_node_destroy(&tree->node);
}

// --- clients / tabs ------------------------------------------------------------

int Window::indexOf(const Client *c) const {
    for (size_t i = 0; i < clients.size(); ++i)
        if (clients[i] == c)
            return static_cast<int>(i);
    return -1;
}

void Window::attachClient(Client *c, bool activate, int pos) {
    if (c->window && c->window != this) {
        // its own window's size (from before it was maximized): back when it is detached
        Window *old = c->window;
        if (old->clients.size() == 1) {
            c->ownW = old->maxH && old->savedW > 0 ? old->savedW : old->w;
            c->ownH = old->maxV && old->savedH > 0 ? old->savedH : old->h;
        }
        old->removeClient(c); // may delete the old window
    }
    c->window = this;
    if (c->tree)
        wlr_scene_node_reparent(&c->tree->node, contentTree);
    Client *act = active();
    if (pos < 0 || pos > static_cast<int>(clients.size()))
        pos = static_cast<int>(clients.size());
    clients.insert(clients.begin() + pos, c);
    if (act)
        activeIndex = static_cast<size_t>(indexOf(act));
    if (activate || clients.size() == 1)
        activeIndex = static_cast<size_t>(pos);
    // a tab that joins has the window's states: told nothing, a terminal that
    // joined a maximized window took the size of one that is not (whole
    // lines of text: a gap above the toolbar), and one dragged out of it
    // stayed maximized (the new window it gets is not). Not the window made
    // for a client that maps: its states are its own, applied after this
    // (telling an X11 client "not fullscreen" clears the fullscreen it asked
    // for before it mapped: a game came up as a window)
    if (!m_mappingFirst) {
        c->setMaximized(maxH, maxV);
        uint32_t edges = 0;
        if (maxH)
            edges |= WLR_EDGE_LEFT | WLR_EDGE_RIGHT;
        if (maxV)
            edges |= WLR_EDGE_TOP | WLR_EDGE_BOTTOM;
        c->setTiled(edges);
        c->setFullscreen(fullscreen);
    }
    showActiveClient();
    if (act && active() == c && (c->width() != w || c->height() != h))
        coverWith(act);
    applyGeometry();
    configureClients();
    server.notifyWindowChanged(this);
}

void Window::removeClient(Client *c) {
    int idx = indexOf(c);
    if (idx < 0)
        return;
    if (m_cover)
        endCover();
    if (c->tree)
        wlr_scene_node_reparent(&c->tree->node, server.stagingTree);
    c->window = nullptr;
    clients.erase(clients.begin() + idx);
    if (clients.empty()) {
        server.removeWindow(this);
        delete this;
        return;
    }
    if (static_cast<size_t>(idx) < activeIndex || activeIndex >= clients.size())
        activeIndex = activeIndex > 0 ? activeIndex - 1 : 0;
    showActiveClient();
    applyGeometry(); // one tab left: maybe no titlebar any more
    configureClients();
    if (focusedState)
        server.focusWindow(this);
    server.notifyWindowChanged(this);
}

void Window::detachClient(Client *c) {
    if (clients.size() < 2 || indexOf(c) < 0)
        return;
    if (m_cover)
        endCover();
    int ox = x + 20, oy = y + 20;
    // remove without destroying ourselves
    int idx = indexOf(c);
    if (c->tree)
        wlr_scene_node_reparent(&c->tree->node, server.stagingTree);
    c->window = nullptr;
    clients.erase(clients.begin() + idx);
    if (activeIndex >= clients.size())
        activeIndex = clients.size() - 1;
    showActiveClient();
    applyGeometry(); // one tab left: maybe no titlebar any more
    configureClients();

    Window *nw = new Window(server, nullptr);
    // the size it had before it joined (the window may be maximized since)
    int dw = c->ownW > 0 ? c->ownW : w, dh = c->ownH > 0 ? c->ownH : h;
    nw->w = dw;
    nw->h = dh;
    nw->workspace = workspace;
    nw->layer = layer;
    // as the program wants it (Steam: none; a terminal out of Steam's window: ours)
    nw->deco = c->wantsDecorations() ? (deco ? deco : DECO_NORMAL) : DECO_NONE;
    nw->attachClient(c, true);
    nw->x = ox;
    nw->y = oy;
    server.addWindow(nw);
    nw->setLayer(layer);
    nw->moveResize(ox, oy, dw, dh);
    server.focusWindow(nw, true);
    server.notifyWindowChanged(this);
}

void Window::coverWith(Client *prev) {
    if (!m_cover) { // a cover going on stays: it is the tab last shown at the window's size
        if (!prev || !prev->tree || prev == active())
            return;
        m_cover = prev;
    }
    showActiveClient();
    if (!m_coverTimer)
        m_coverTimer = wl_event_loop_add_timer(server.loop, [](void *d) {
            static_cast<Window *>(d)->endCover();
            return 0;
        }, this);
    wl_event_source_timer_update(m_coverTimer, 1500); // a client that never answers
}

void Window::endCover() {
    if (!m_cover)
        return;
    m_cover = nullptr;
    if (m_coverTimer)
        wl_event_source_timer_update(m_coverTimer, 0);
    showActiveClient(); // the other tabs hidden, the active one back in the window
}

void Window::activateClient(Client *c) {
    int idx = indexOf(c);
    if (idx < 0)
        return;
    Client *prev = active();
    activeIndex = static_cast<size_t>(idx);
    // a tab that has not drawn at the window's size yet (it was hidden when
    // the window was resized or maximized) is covered until it has
    // (clientCommitted) by the tab last shown at that size: the one before,
    // or the one covering already (hovering on across the tabs)
    bool stale = c->width() != w || c->height() != h;
    if (m_cover && (c == m_cover || !stale)) {
        endCover(); // back on the covering tab, or one at the window's size
    } else if (stale) {
        configureClients();
        if (m_cover)
            showActiveClient(); // the same cover goes on
        else if (prev && prev != c)
            coverWith(prev);
        else
            showActiveClient();
    } else {
        showActiveClient();
    }
    frame->render();
    if (focusedState)
        server.focusWindow(this);
    server.notifyWindowChanged(this);
}

void Window::activateTab(int index) {
    if (index < 0 || static_cast<size_t>(index) >= clients.size())
        return;
    activateClient(clients[index]);
}

void Window::nextTab(int delta) {
    if (clients.size() < 2)
        return;
    int n = static_cast<int>(clients.size());
    activateTab(((static_cast<int>(activeIndex) + delta) % n + n) % n);
}

void Window::moveClientTo(Client *c, int pos) {
    int i = indexOf(c);
    int n = static_cast<int>(clients.size());
    if (i < 0 || n < 2)
        return;
    Client *act = active();
    clients.erase(clients.begin() + i);
    if (pos > i)
        --pos;
    pos = std::clamp(pos, 0, n - 1);
    clients.insert(clients.begin() + pos, c);
    activeIndex = static_cast<size_t>(indexOf(act));
    frame->layout();
    server.notifyWindowChanged(this);
}

void Window::moveTab(int delta) {
    int n = static_cast<int>(clients.size());
    if (n < 2)
        return;
    int i = static_cast<int>(activeIndex);
    int j = std::clamp(i + delta, 0, n - 1);
    if (i == j)
        return;
    std::swap(clients[i], clients[j]);
    activeIndex = j;
    frame->layout();
    server.notifyWindowChanged(this); // the iconbar's buttons follow the tabs
}

void Window::showActiveClient() {
    Client *act = active();
    for (Client *c : clients) {
        bool on = c == act;
        c->setVisible(on);
        if (c->tree) {
            wlr_scene_node_set_enabled(&c->tree->node, on);
            placeClient(c);
        }
    }
    // the active tab has not drawn at the window's size yet: the tab shown
    // before stays instead (coverWith). The active one's picture is out of
    // sight, it may be larger than the window (an old maximized size showed
    // past the window's edges), and still enabled (frame callbacks for
    // surfaces outside the outputs: it goes on drawing).
    if (m_cover && m_cover != act && m_cover->tree) {
        wlr_scene_node_set_enabled(&m_cover->tree->node, true);
        wlr_scene_node_raise_to_top(&m_cover->tree->node);
        if (act && act->tree)
            wlr_scene_node_set_position(&act->tree->node, -100000, -100000);
    }
}

// --- geometry --------------------------------------------------------------------

int Window::frameWidth() const { return frame->left + w + frame->right; }

int Window::frameHeight() const {
    if (shaded && frame->titleHeight > 0)
        return frame->top;
    return frame->top + h + frame->bottom;
}

wlr_box Window::contentBox() const { return {x + frame->left, y + frame->top, w, h}; }

void Window::applySizeHints(int &nw, int &nh, bool ignore_inc) const {
    Client *c = active();
    if (!c) {
        nw = std::max(1, nw);
        nh = std::max(1, nh);
        return;
    }
    SizeHints sh = c->sizeHints();
    if (ignoreSizeHints) // apps [IgnoreSizeHints]: any size
        sh = SizeHints{};
    if (!ignore_inc) {
        if (sh.incW > 1)
            nw = sh.baseW + ((nw - sh.baseW) / sh.incW) * sh.incW;
        if (sh.incH > 1)
            nh = sh.baseH + ((nh - sh.baseH) / sh.incH) * sh.incH;
    }
    nw = std::max(nw, std::max(1, sh.minW));
    nh = std::max(nh, std::max(1, sh.minH));
    if (sh.maxW > 0)
        nw = std::min(nw, sh.maxW);
    if (sh.maxH > 0)
        nh = std::min(nh, sh.maxH);
}

void Window::configureClients() {
    wlr_box cb = contentBox();
    bool framed = frame->left || frame->top || frame->right || frame->bottom;
    for (Client *c : clients) {
        c->configure(cb.x, cb.y, w, h);
        placeClient(c);
        c->clipToGeometry(framed);
    }
}

void Window::placeClient(Client *c) {
    if (!c->tree)
        return;
    int dx, dy;
    c->contentOffset(dx, dy);
    wlr_scene_node_set_position(&c->tree->node, dx, dy);
    roundClients();
}

void Window::roundClients() {
#ifdef FBWL_ROUNDED_CLIP
    wlr_box box;
    float radius[4];
    bool round = frame && frame->clientRoundedClip(box, radius);
    for (Client *c : clients) {
        wlr_scene_tree *surfaces = c->tree ? c->surfacesTree() : nullptr;
        if (!surfaces)
            continue;
        if (!round) {
            wlr_scene_tree_set_rounded_clip(surfaces, nullptr, nullptr);
            continue;
        }
        // the frame's inside (window coordinates) where the surfaces' tree
        // is: the content at frame->left, frame->top, the client in it at
        // its offset, the surfaces' tree in the client's (from the layout,
        // not the scene: that may not have the new positions yet)
        int dx, dy;
        c->contentOffset(dx, dy);
        int ox = frame->left + dx, oy = frame->top + dy;
        for (wlr_scene_node *n = &surfaces->node; n != &c->tree->node && n->parent; n = &n->parent->node) {
            ox += n->x;
            oy += n->y;
        }
        wlr_box b = box;
        b.x -= ox;
        b.y -= oy;
        wlr_scene_tree_set_rounded_clip(surfaces, &b, radius);
    }
#endif
}

void Window::applyGeometry() {
    wlr_scene_node_set_position(&tree->node, x, y);
    frame->layout();
    wlr_scene_node_set_position(&contentTree->node, frame->left, frame->top);
    wlr_scene_node_set_enabled(&contentTree->node, !(shaded && frame->titleHeight > 0));
}

void Window::moveResize(int nx, int ny, int nw, int nh) {
    // a geometry set now (the user moved or resized it) replaces one waiting
    // for its client's picture (maximized a moment ago)
    m_pendingGeom.on = false;
    if (m_pendingTimer)
        wl_event_source_timer_update(m_pendingTimer, 0);
    bool size_changed = nw != w || nh != h;
    x = nx;
    y = ny;
    w = std::max(1, nw);
    h = std::max(1, nh);
    applyGeometry();
    configureClients();
    if (size_changed && server.foreignToplevels)
        server.foreignToplevels->update(this);
}

void Window::moveResizeWhenDrawn(int nx, int ny, int nw, int nh) {
    Client *c = active();
    nw = std::max(1, nw);
    nh = std::max(1, nh);
    if (!c || c->kind() == Client::Kind::Xwayland || (nw == w && nh == h)) {
        m_pendingGeom.on = false;
        moveResize(nx, ny, nw, nh);
        return;
    }
    m_pendingGeom = {true, nx, ny, nw, nh};
    // the clients' position is the content's, as in configureClients
    for (Client *o : clients)
        o->configure(nx + frame->left, ny + frame->top, nw, nh);
    if (!m_pendingTimer)
        m_pendingTimer = wl_event_loop_add_timer(server.loop, [](void *d) {
            static_cast<Window *>(d)->applyPendingGeom();
            return 0;
        }, this);
    wl_event_source_timer_update(m_pendingTimer, 500);
}

void Window::applyPendingGeom() {
    if (!m_pendingGeom.on)
        return;
    auto g = m_pendingGeom;
    moveResize(g.x, g.y, g.w, g.h); // clears m_pendingGeom
    frame->render();
    if (server.foreignToplevels)
        server.foreignToplevels->update(this);
}

void Window::moveResizeFrame(int fx, int fy, int fw, int fh) {
    int nw = fw - frame->left - frame->right;
    int nh = fh - frame->top - frame->bottom;
    moveResize(fx, fy, nw, nh);
}

void Window::center(const wlr_box &a) {
    move(a.x + (a.width - frameWidth()) / 2, a.y + (a.height - frameHeight()) / 2);
}

// A client drew a new picture. The window's size is ours (all its tabs are
// configured to it); a Wayland client may choose another, which the window
// then takes. Only the active tab counts, and only once it has answered
// every size it was sent: until then its picture is an old one (a tab that
// was hidden while the window was resized or maximized, or a frame drawn
// before it saw the latest configure) and taking its size undid ours (a
// resized maximized window of tabs became maximized again when they were
// hovered). While the user resizes, the frame follows its pictures.
void Window::clientCommitted(Client *c) {
    if (c != active())
        return; // a hidden tab: its sizes never count
    int cw = c->width(), ch = c->height();
    // a tab that became active (or joined) and has not drawn at the window's
    // size yet is covered by the one before until it has (coverWith)
    if (m_cover) {
        if ((cw != w || ch != h) && c->configurePending())
            return; // still an old picture
        endCover(); // at the window's size, or its answer is a size of its own
    }
    // a size we asked for (maximizing): the frame changes once the client
    // has drawn at it, or answered it with a size of its own
    if (m_pendingGeom.on) {
        if ((cw != m_pendingGeom.w || ch != m_pendingGeom.h) && c->configurePending())
            return;
        applyPendingGeom();
    }
    placeClient(c);
    c->clipToGeometry(frame->left || frame->top || frame->right || frame->bottom);
    if (cw <= 0 || ch <= 0 || (cw == w && ch == h))
        return;
    if (fullscreen) {
        // keep the window covering the output, centre a smaller client
        return;
    }
    // X11 windows cannot change their size on their own: they ask with a
    // ConfigureRequest (handled in XwlClient). The size wlroots reports for
    // them lags behind our configures while they are resized, so adopting it
    // here would configure the stale size again, then the next stale one,
    // forever while the client keeps drawing (Steam pulsed after resizing).
    // Only Wayland clients choose their own size.
    if (c->kind() == Client::Kind::Xwayland)
        return;
    // during a resize by the user (and for its last size, which comes after
    // the button was released) keep the dragged edge's opposite side still
    bool resizing = server.isMovingOrResizing(this) || (resizeEdges && server.nowMsec() - resizeEndMs < 1000);
    if (!resizing)
        resizeEdges = 0;
    // an old picture (sizes sent it has not answered): not the size it wants
    if (!resizing && c->configurePending())
        return;
    int nx = x, ny = y;
    if (resizeEdges & WLR_EDGE_LEFT)
        nx = resizeAnchorX - (frame->left + cw + frame->right);
    if (resizeEdges & WLR_EDGE_TOP)
        ny = resizeAnchorY - (frame->top + ch + frame->bottom);
    // a program that grows on its own (Firefox' window for a dragged out
    // tab is placed small and then takes the size of the one it came from)
    // stays on the screen if it was on it: its edges and buttons in reach;
    // larger than the area it is asked to shrink to it
    bool shrink = false;
    int fitW = cw, fitH = ch;
    if (!resizing && !isMaximized() && !maxH && !maxV) {
        Output *o = server.outputForWindow(this);
        wlr_box a = o ? server.usableArea(o) : wlr_box{};
        int ofw = frameWidth(), ofh = frameHeight();
        int fw = frame->left + cw + frame->right, fh = frame->top + ch + frame->bottom;
        bool was_inside = a.width > 0 && x >= a.x && y >= a.y && x + ofw <= a.x + a.width && y + ofh <= a.y + a.height;
        if (was_inside && (x + fw > a.x + a.width || y + fh > a.y + a.height)) {
            nx = std::clamp(nx, a.x, std::max(a.x, a.x + a.width - fw));
            ny = std::clamp(ny, a.y, std::max(a.y, a.y + a.height - fh));
            if (fw > a.width || fh > a.height) {
                shrink = true;
                fitW = std::max(1, std::min(cw, a.width - frame->left - frame->right));
                fitH = std::max(1, std::min(ch, a.height - frame->top - frame->bottom));
            }
        }
    }
    x = nx;
    y = ny;
    w = cw;
    h = ch;
    applyGeometry();
    if (shrink)
        resizeClient(fitW, fitH);
    // other tabs follow the active client
    wlr_box cb = contentBox();
    for (Client *o : clients)
        if (o != c)
            o->configure(cb.x, cb.y, w, h);
    if (server.foreignToplevels)
        server.foreignToplevels->update(this);
}

void Window::ensureOnScreen() {
    wlr_box fb = frameBox();
    for (Output *o : server.outputs) {
        wlr_box inter;
        if (wlr_box_intersection(&inter, &fb, &o->box) && inter.width > 16 && inter.height > 16)
            return;
    }
    // onto a monitor that has a size (not one still being set up: that
    // put windows half outside the top left corner)
    Output *o = server.cursorOutput();
    if (!o || o->box.width <= 0 || o->box.height <= 0)
        o = server.primaryOutput();
    if (!o || o->box.width <= 0 || o->box.height <= 0)
        return;
    wlr_box a = server.usableArea(o);
    if (a.width > 0 && a.height > 0)
        center(a);
}

// --- state -------------------------------------------------------------------------

bool Window::isVisible() const {
    return !minimized && onWorkspace(server.currentWorkspace) && !server.showingDesktop;
}

void Window::updateVisibility() {
    bool vis = !minimized && onWorkspace(server.currentWorkspace);
    if (server.showingDesktop && layer != Layer::Desktop && !sticky)
        vis = false;
    wlr_scene_node_set_enabled(&tree->node, vis);
}

void Window::setFocused(bool on) {
    if (focusedState == on)
        return;
    focusedState = on;
    if (on && urgent)
        setUrgent(false); // noticed
    for (Client *c : clients)
        c->setActivated(on && c == active());
    applyGeometry(); // border width may differ between focus states
    configureClients();
    setAlpha(focusAlpha, unfocusAlpha);
}

void Window::setLayer(Layer l) {
    layer = l;
    wlr_scene_node_reparent(&tree->node, server.treeFor(l));
    raise();
}

void Window::raise() {
    wlr_scene_node_raise_to_top(&tree->node);
    // transients stay above their parent
    for (Window *o : server.windows)
        if (o != this && o->transientParent() == this && o->layer == layer)
            wlr_scene_node_raise_to_top(&o->tree->node);
    server.pointerFocusUpdate();
}

void Window::lower() {
    // a transient lowers together with its parent
    if (Window *p = transientParent()) {
        p->lower();
        return;
    }
    wlr_scene_node_lower_to_bottom(&tree->node);
    for (Window *o : server.windows)
        if (o != this && o->transientParent() == this)
            wlr_scene_node_place_above(&o->tree->node, &tree->node);
    server.pointerFocusUpdate();
}

void Window::iconify() {
    if (minimized)
        return;
    minimized = true;
    for (Client *c : clients)
        c->setMinimized(true);
    updateVisibility();
    // transients follow the parent
    for (Window *o : server.windows)
        if (o != this && o->transientParent() == this)
            o->iconify();
    if (server.focused == this)
        server.revertFocus();
    server.notifyWindowChanged(this);
}

void Window::deiconify(bool do_focus) {
    if (!onWorkspace(server.currentWorkspace))
        server.setWorkspace(workspace);
    bool was = minimized;
    minimized = false;
    for (Client *c : clients)
        c->setMinimized(false);
    updateVisibility();
    if (was)
        for (Window *o : server.windows)
            if (o != this && o->transientParent() == this)
                o->deiconify(false);
    if (do_focus)
        server.focusWindow(this, true);
    server.notifyWindowChanged(this);
}

void Window::toggleMinimize() {
    if (minimized)
        deiconify(true);
    else
        iconify();
}

void Window::maximize(bool horz, bool vert) {
    bool nh = maxH, nv = maxV;
    if (horz && vert) {
        // "Maximize" toggles both: unmaximize if any direction is maximized
        bool any = maxH || maxV;
        nh = nv = !any;
    } else {
        if (horz)
            nh = !maxH;
        if (vert)
            nv = !maxV;
    }
    setMaximized(nh, nv);
}

void Window::setMaximized(bool nh, bool nv) {
    if (fullscreen)
        setFullscreen(false);
    if (shaded)
        setShaded(false);
    Output *o = server.outputForWindow(this);
    if (!o)
        return;
    wlr_box area = server.config.scrBool("fullMaximization", false) ? server.fullArea(o)
                                                                    : server.usableArea(o);
    if (!maxH && nh) {
        savedX = x;
        savedW = w;
    }
    if (!maxV && nv) {
        savedY = y;
        savedH = h;
    }
    int nx = x, ny = y, nw = w, nhh = h;
    int ex = frame->left + frame->right, ey = frame->top + frame->bottom;
    if (nh) {
        nx = area.x;
        nw = area.width - ex;
    } else if (maxH) {
        nx = savedX;
        nw = savedW;
    }
    if (nv) {
        ny = area.y;
        nhh = area.height - ey;
    } else if (maxV) {
        ny = savedY;
        nhh = savedH;
    }
    maxH = nh;
    maxV = nv;
    bool ignore_inc = server.config.scrBool("maxIgnoreIncrement", true);
    applySizeHints(nw, nhh, ignore_inc && (nh || nv));
    for (Client *c : clients) {
        c->setMaximized(nh, nv);
        uint32_t edges = 0;
        if (nh)
            edges |= WLR_EDGE_LEFT | WLR_EDGE_RIGHT;
        if (nv)
            edges |= WLR_EDGE_TOP | WLR_EDGE_BOTTOM;
        c->setTiled(edges);
    }
    moveResizeWhenDrawn(nx, ny, nw, nhh);
    frame->render(); // maximize button picture
    server.notifyWindowChanged(this);
}

void Window::setFullscreen(bool on) {
    if (fullscreen == on)
        return;
    Output *o = server.outputForWindow(this);
    if (on) {
        savedGeom = {x, y, w, h};
        hasSavedGeom = true;
        layerBeforeFullscreen = layer;
        fullscreen = true;
        frame->layout();
        for (Client *c : clients)
            c->setFullscreen(true);
        setLayer(Layer::AboveDock);
        if (o)
            moveResize(o->box.x, o->box.y, o->box.width, o->box.height);
    } else {
        fullscreen = false;
        for (Client *c : clients)
            c->setFullscreen(false);
        setLayer(layerBeforeFullscreen);
        frame->layout();
        if (hasSavedGeom)
            moveResize(savedGeom.x, savedGeom.y, savedGeom.width, savedGeom.height);
        if (maxH || maxV) {
            bool h_ = maxH, v_ = maxV;
            maxH = maxV = false;
            setMaximized(h_, v_);
        }
    }
    server.arrangeOutputs();
    server.notifyWindowChanged(this);
}

void Window::setShaded(bool on) {
    if (on && !(deco & DECO_TITLEBAR))
        return;
    if (shaded == on)
        return;
    shaded = on;
    applyGeometry();
    server.notifyWindowChanged(this);
}

void Window::setSticky(bool on) {
    sticky = on;
    if (!on)
        workspace = server.currentWorkspace;
    updateVisibility();
    frame->render();
    server.notifyWindowChanged(this);
}

unsigned Window::roundCorners() const {
    return roundCornersRuleSet ? roundCornersRule : server.theme.window.corners;
}

int Window::roundRadius() const { return roundRadiusRule >= 0 ? roundRadiusRule : server.theme.window.cornerRadius; }

void Window::setDeco(unsigned mask) {
    deco = mask;
    applyGeometry();
    configureClients();
}

void Window::toggleDecor() {
    if (deco != DECO_NONE) {
        savedDeco = deco;
        setDeco(DECO_NONE);
    } else {
        setDeco(savedDeco ? savedDeco : DECO_NORMAL);
    }
}

void Window::setWorkspace(int ws) {
    workspace = std::clamp(ws, 0, std::max(0, server.workspaceCount - 1));
    updateVisibility();
    server.notifyWindowChanged(this);
}

void Window::setAlpha(int fa, int ua) {
    focusAlpha = std::clamp(fa, 0, 255);
    unfocusAlpha = std::clamp(ua, 0, 255);
    float a = (focusedState ? focusAlpha : unfocusAlpha) / 255.0f;
    wlr_scene_node_for_each_buffer(
        &tree->node,
        [](wlr_scene_buffer *b, int, int, void *data) {
            wlr_scene_buffer_set_opacity(b, *static_cast<float *>(data));
        },
        &a);
}

void Window::close() {
    if (Client *c = active())
        c->sendClose();
}

void Window::kill() {
    if (Client *c = active())
        c->kill();
}

void Window::redraw() { frame->render(); }

void Window::updateFrame() {
    if (!customAlpha) // the Transparency settings may have changed
        setAlpha(server.config.scrInt("window.focus.alpha", 255), server.config.scrInt("window.unfocus.alpha", 255));
    frame->setButtonLayout(parseButtons(server.config.scr("titlebar.left", "Stick")),
                           parseButtons(server.config.scr("titlebar.right", "Shade Minimize Maximize Close")));
    applyGeometry();
    configureClients();
}

cairo_surface_t *Window::icon(int px) const {
    Client *c = active();
    return c ? c->icon(px) : nullptr;
}

std::string Window::title() const {
    if (!titleOverride.empty())
        return titleOverride;
    Client *c = active();
    return c ? c->displayTitle() : std::string();
}

bool Window::isTransient() const {
    Client *c = active();
    return c && c->transientFor();
}

Window *Window::transientParent() const {
    Client *c = active();
    if (!c)
        return nullptr;
    Client *p = c->transientFor();
    return p ? p->window : nullptr;
}

// fluxbox' AttentionNoticeHandler: the titlebar and the iconbar button
// switch between the focused and the unfocused look every
// demandsAttentionTimeout ms (0: the focused look, no flashing) until the
// window has the focus
void Window::setUrgent(bool on) {
    if (on && focusedState)
        return;
    if (urgent == on)
        return;
    urgent = on;
    m_flashOn = on;
    if (on) {
        if (!m_flashTimer)
            m_flashTimer = wl_event_loop_add_timer(server.loop, [](void *d) {
                static_cast<Window *>(d)->flash();
                return 0;
            }, this);
        int ms = server.config.scrInt("demandsAttentionTimeout", 500);
        if (ms > 0)
            wl_event_source_timer_update(m_flashTimer, ms);
    } else {
        if (m_flashTimer)
            wl_event_source_timer_update(m_flashTimer, 0);
        for (Client *c : clients)
            c->attentionNoticed();
    }
    frame->render();
    if (server.toolbar)
        server.toolbar->update();
    server.notifyWindowChanged(this);
}

void Window::flash() {
    if (!urgent)
        return;
    m_flashOn = !m_flashOn;
    frame->render();
    if (server.toolbar)
        server.toolbar->update();
    int ms = server.config.scrInt("demandsAttentionTimeout", 500);
    if (ms > 0)
        wl_event_source_timer_update(m_flashTimer, ms);
}

Window *Window::modalChild() const {
    for (Window *o : server.windows)
        if (o != this && o->transientParent() == this && !o->minimized && o->active() && o->active()->isModal())
            return o;
    return nullptr;
}

void Window::parentChanged() {
    Window *p = transientParent();
    if (p && p != this) {
        // like a dialog that had it from the start: the parent's workspace
        // and layer, and centred over it if it was only just shown
        if (workspace != p->workspace || sticky != p->sticky) {
            sticky = p->sticky;
            setWorkspace(p->workspace);
            if (server.focused == this && !isVisible())
                server.revertFocus();
        }
        if (layer != p->layer)
            setLayer(p->layer);
        uint32_t shown = server.nowMsec() - m_shownAtMs;
        FBWL_TRACE(Place, "place: \"%s\" names its parent \"%s\" %u ms after it was shown%s", title().c_str(),
                   p->title().c_str(), shown, shown < 1000u ? ": placed again" : ": stays where it is");
        if (shown < 1000u)
            placeWindow(server, this);
    }
    server.restack();
    if (server.focused == p && p && p->modalChild() == this)
        server.focusWindow(this, true);
}

} // namespace fbwl
