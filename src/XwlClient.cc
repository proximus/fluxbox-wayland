// XwlClient.cc - X11 clients through XWayland.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Client.hh"
#include "Output.hh"
#include "Server.hh"
#include "Slit.hh"
#include "Window.hh"

#include <cstring>

namespace fbwl {

// FBWL_TRACE_X11=1 logs what X11 clients request and what we answer, to
// debug clients that fight the window manager (resizing, focus loops).
static bool traceX11() {
    static const bool on = [] {
        const char *e = getenv("FBWL_TRACE_X11");
        return e && *e && *e != '0';
    }();
    return on;
}
#define XTRACE(xs, fmt, ...)                                                                        \
    do {                                                                                            \
        if (traceX11())                                                                             \
            wlr_log(WLR_INFO, "x11 0x%x %s: " fmt, (xs)->window_id, (xs)->title ? (xs)->title : "", \
                    ##__VA_ARGS__);                                                                 \
    } while (0)

// X11 applications draw at the real resolution (see Server::xScale):
// layout <-> X11 pixel coordinates, and the size their buffers are shown at.
static int toX(double v, double scale) { return static_cast<int>(std::lround(v * scale)); }
static int fromX(double v, double scale) { return static_cast<int>(std::lround(v / scale)); }

// wlroots maps the pointer into the surface as if it was shown at its
// buffer size: convert to X11 pixels when it is shown smaller (or larger)
static bool xwlPointAcceptsInput(wlr_scene_buffer *b, double *sx, double *sy) {
    wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(b);
    if (!ss)
        return false;
    int w = ss->surface->current.width, h = ss->surface->current.height;
    if (b->dst_width > 0 && b->dst_height > 0 && w > 0 && h > 0) {
        *sx *= double(w) / b->dst_width;
        *sy *= double(h) / b->dst_height;
    }
    return wlr_surface_point_accepts_input(ss->surface, *sx, *sy);
}

// Show an X11 surface at the layout size w x h (its buffer is in X11
// pixels). Called after wlroots set its size on a commit.
static void showXwlSurfaceAt(wlr_scene_surface *ss, int w, int h) {
    if (!ss || !ss->buffer)
        return;
    wlr_scene_buffer *b = ss->buffer;
    b->point_accepts_input = xwlPointAcceptsInput;
    int sw = ss->surface->current.width, sh = ss->surface->current.height;
    if (sw <= 0 || sh <= 0 || w <= 0 || h <= 0 || (w == sw && h == sh))
        return;
    wlr_scene_buffer_set_dest_size(b, w, h);
    // the opaque region is in buffer pixels, the scene wants layout ones
    pixman_region32_t opaque;
    pixman_region32_init(&opaque);
    if (w * sh == h * sw) // same aspect: scale it, else (stretched) none
        wlr_region_scale(&opaque, &ss->surface->current.opaque, float(w) / sw);
    wlr_scene_buffer_set_opaque_region(b, &opaque);
    pixman_region32_fini(&opaque);
}

// wlroots 0.19 maps an XWayland surface in a commit handler that it only
// installs when it pairs the surface with its X11 window. XWayland pairs
// them twice: WL_SURFACE_SERIAL over X11 and xwayland_surface_v1.set_serial
// with the commit over Wayland. When the commit is handled first, the
// pairing comes later (with the X11 message) and the surface already has
// its buffer but is not mapped; a window that does not draw again (a dock
// app, a static window) stays invisible. Map it at the pairing, as the
// commit would have.
static void mapIfCommittedBeforePairing(wlr_xwayland_surface *xs) {
    wlr_surface *s = xs->surface;
    if (s && !s->mapped && wlr_surface_has_buffer(s)) {
        wlr_log(WLR_INFO, "x11 0x%x: its surface was committed before it was paired: mapping it", xs->window_id);
        wlr_surface_map(s);
    }
}

// Override redirect windows (menus, tooltips, ...) are shown as is.
class Unmanaged {
public:
    Unmanaged(Server &s, wlr_xwayland_surface *xs) : m_server(s), m_xs(xs) {
        m_tag = {NodeTag::Unmanaged, this};
        m_associate.connect(&xs->events.associate, [this](void *) {
            m_map.connect(&m_xs->surface->events.map, [this](void *) { onMap(); });
            m_unmap.connect(&m_xs->surface->events.unmap, [this](void *) { onUnmap(); });
            mapIfCommittedBeforePairing(m_xs);
        });
        m_dissociate.connect(&xs->events.dissociate, [this](void *) {
            m_map.disconnect();
            m_unmap.disconnect();
        });
        m_reqConfigure.connect(&xs->events.request_configure, [this](void *data) {
            auto *ev = static_cast<wlr_xwayland_surface_configure_event *>(data);
            wlr_xwayland_surface_configure(m_xs, ev->x, ev->y, ev->width, ev->height);
        });
        m_setGeometry.connect(&xs->events.set_geometry, [this](void *) { place(); });
        m_destroy.connect(&xs->events.destroy, [this](void *) {
            onUnmap();
            m_server.unmanaged.remove(this);
            delete this;
        });
        s.unmanaged.push_back(this);
    }

    wlr_xwayland_surface *xsurface() const { return m_xs; }

    // position and size in the layout (X11 coordinates are real pixels)
    void place() {
        if (!m_tree)
            return;
        double sc = m_server.xScale;
        wlr_scene_node_set_position(&m_tree->node, fromX(m_xs->x, sc), fromX(m_xs->y, sc));
        if (m_xs->surface)
            showXwlSurfaceAt(m_surfaceNode, fromX(m_xs->surface->current.width, sc),
                             fromX(m_xs->surface->current.height, sc));
    }

private:
    void onMap() {
        if (m_tree)
            return;
        // the X11 tray's icon containers (fluxbox-wayland-xembed): their
        // pictures go to the tray, the windows are not shown
        if (m_xs->instance && !strcmp(m_xs->instance, "fbwl-xembed"))
            return;
        m_tree = wlr_scene_tree_create(m_server.unmanagedTree);
        m_tree->node.data = &m_tag;
        m_surfaceNode = wlr_scene_surface_create(m_tree, m_xs->surface);
        // after the scene's own commit handler, which resets the size
        m_commit.connect(&m_xs->surface->events.commit, [this](void *) { place(); });
        place();
        if (wlr_xwayland_surface_override_redirect_wants_focus(m_xs))
            m_server.setKeyboardFocus(m_xs->surface);
    }
    void onUnmap() {
        if (!m_tree)
            return;
        m_commit.disconnect();
        wlr_scene_node_destroy(&m_tree->node);
        m_tree = nullptr;
        m_surfaceNode = nullptr;
        if (m_xs->surface && m_server.seat->keyboard_state.focused_surface == m_xs->surface) {
            // give focus back to the focused window
            if (m_server.focused)
                m_server.focusWindow(m_server.focused);
        }
    }

    Server &m_server;
    wlr_xwayland_surface *m_xs;
    wlr_scene_tree *m_tree = nullptr;
    wlr_scene_surface *m_surfaceNode = nullptr;
    NodeTag m_tag;
    Listener m_associate, m_dissociate, m_map, m_unmap, m_reqConfigure, m_setGeometry, m_destroy, m_commit;
};

void xwaylandScaleChanged(Unmanaged *u) { u->place(); }

namespace {

class XwlClient : public Client {
public:
    XwlClient(Server &s, wlr_xwayland_surface *xs) : Client(s), m_xs(xs), m_windowId(xs->window_id) {
        xs->data = this;
        tree = wlr_scene_tree_create(s.stagingTree);

        m_associate.connect(&xs->events.associate, [this](void *) {
            m_xs->surface->data = this;
            m_map.connect(&m_xs->surface->events.map, [this](void *) { onMap(); });
            m_unmap.connect(&m_xs->surface->events.unmap, [this](void *) { onUnmap(); });
            m_commit.connect(&m_xs->surface->events.commit, [this](void *) {
                handleCommit();
                resizeCommitted();
            });
            mapIfCommittedBeforePairing(m_xs);
        });
        m_dissociate.connect(&xs->events.dissociate, [this](void *) {
            m_map.disconnect();
            m_unmap.disconnect();
            m_commit.disconnect();
        });
        m_reqConfigure.connect(&xs->events.request_configure, [this](void *data) {
            auto *ev = static_cast<wlr_xwayland_surface_configure_event *>(data);
            XTRACE(m_xs, "request configure %d,%d %dx%d mask 0x%x%s", ev->x, ev->y, ev->width, ev->height,
                   ev->mask, window ? (server.isMovingOrResizing(window) ? " (during drag: ignored)" : "")
                                    : " (not mapped)");
            if (server.slit && server.slit->has(this)) {
                // a dock app: its size, our place for it
                wlr_xwayland_surface_configure(m_xs, m_xs->x, m_xs->y, ev->width, ev->height);
                server.slit->clientResized(this);
                return;
            }
            if (!window) {
                wlr_xwayland_surface_configure(m_xs, ev->x, ev->y, ev->width, ev->height);
                return;
            }
            // honour size changes, keep fluxbox' idea of the position
            // unless the app asked for a move explicitly
            wlr_box cb = window->contentBox();
            double sc = server.xScale;
            int nx = window->x, ny = window->y;
            if (ev->mask & (XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y)) {
                nx = fromX(ev->x, sc) - window->frame->left;
                ny = fromX(ev->y, sc) - window->frame->top;
            }
            int nw = (ev->mask & XCB_CONFIG_WINDOW_WIDTH) ? fromX(ev->width, sc) : cb.width;
            int nh = (ev->mask & XCB_CONFIG_WINDOW_HEIGHT) ? fromX(ev->height, sc) : cb.height;
            // the window manager decides while maximized/fullscreen and while
            // the user moves or resizes the window: answer with the current
            // geometry, otherwise the app and the drag fight each other
            if (window->fullscreen || window->isMaximized() || server.isMovingOrResizing(window)) {
                m_forceSend = true; // answer even if nothing changed
                configure(cb.x, cb.y, cb.width, cb.height);
                return;
            }
            window->moveResize(nx, ny, nw, nh);
        });
        m_reqMove.connect(&xs->events.request_move, [this](void *) {
            XTRACE(m_xs, "request move");
            handleRequestMove();
        });
        m_reqResize.connect(&xs->events.request_resize, [this](void *data) {
            auto *ev = static_cast<wlr_xwayland_resize_event *>(data);
            XTRACE(m_xs, "request resize edges 0x%x", ev->edges);
            handleRequestResize(ev->edges);
        });
        m_reqMaximize.connect(&xs->events.request_maximize, [this](void *) {
            XTRACE(m_xs, "request maximize h=%d v=%d", m_xs->maximized_horz, m_xs->maximized_vert);
            handleRequestMaximize(m_xs->maximized_horz, m_xs->maximized_vert, true);
        });
        m_reqFullscreen.connect(&xs->events.request_fullscreen, [this](void *) {
            XTRACE(m_xs, "request fullscreen %d%s", m_xs->fullscreen, window ? "" : " (not mapped)");
            handleRequestFullscreen(m_xs->fullscreen);
        });
        m_reqMinimize.connect(&xs->events.request_minimize, [this](void *data) {
            auto *ev = static_cast<wlr_xwayland_minimize_event *>(data);
            handleRequestMinimize(ev->minimize);
        });
        // wants attention: the urgency hint set (not while it stays set) or
        // _NET_WM_STATE_DEMANDS_ATTENTION
        m_setHints.connect(&xs->events.set_hints, [this](void *) {
            bool u = urgencyHint();
            if (u && !m_lastUrgency && window)
                window->setUrgent(true);
            m_lastUrgency = u;
        });
        m_reqAttention.connect(&xs->events.request_demands_attention, [this](void *) {
            if (window)
                window->setUrgent(m_xs->demands_attention || urgencyHint());
        });
        m_reqActivate.connect(&xs->events.request_activate, [this](void *) {
            XTRACE(m_xs, "request activate%s", window && server.focused == window && window->active() == this
                                                   ? " (already focused: ignored)" : "");
            handleRequestActivate();
        });
        m_focusIn.connect(&xs->events.focus_in, [this](void *) { XTRACE(m_xs, "focus in (moved by the client)"); });
        m_reqClose.connect(&xs->events.request_close, [this](void *) { sendClose(); });
        m_reqSticky.connect(&xs->events.request_sticky, [this](void *) {
            if (window)
                window->setSticky(m_xs->sticky);
        });
        m_reqShaded.connect(&xs->events.request_shaded, [this](void *) {
            if (window)
                window->setShaded(m_xs->shaded);
        });
        m_reqAbove.connect(&xs->events.request_above, [this](void *) {
            if (window)
                window->setLayer(m_xs->above ? Layer::Top : Layer::Normal);
        });
        m_reqBelow.connect(&xs->events.request_below, [this](void *) {
            if (window)
                window->setLayer(m_xs->below ? Layer::Bottom : Layer::Normal);
        });
        m_setTitle.connect(&xs->events.set_title, [this](void *) { handleTitleChange(); });
        m_setClass.connect(&xs->events.set_class, [this](void *) { handleTitleChange(); });
        m_setDecorations.connect(&xs->events.set_decorations, [this](void *) {
            if (window)
                window->setDeco(wantsDecorations() ? (window->deco ? window->deco : DECO_NORMAL) : DECO_NONE);
        });
        m_destroy.connect(&xs->events.destroy, [this](void *) {
            disconnectAll();
            m_xs->data = nullptr;
            forgetWindowId();
            handleDestroy();
        });
        // its icon (_NET_WM_ICON), now (set before the window manager saw
        // the window) and when it changes (Server::fetchX11Icon)
        s.x11Clients[xs->window_id] = this;
        s.fetchX11Icon(xs->window_id);
    }

    Kind kind() const override { return Kind::Xwayland; }
    wlr_surface *surface() const override { return m_xs->surface; }
    std::string title() const override { return m_xs->title ? m_xs->title : ""; }
    std::string appId() const override { return m_xs->class_ ? m_xs->class_ : ""; }
    std::string instanceName() const override { return m_xs->instance ? m_xs->instance : ""; }
    std::string className() const override { return appId(); }
    std::string role() const override { return m_xs->role ? m_xs->role : ""; }
    pid_t pid() const override { return m_xs->pid; }
    int width() const override { return fromX(m_xs->width, server.xScale); }
    int height() const override { return fromX(m_xs->height, server.xScale); }

    ~XwlClient() override {
        stopPaceTimer();
        forgetWindowId();
    }
    void forgetWindowId() {
        auto it = server.x11Clients.find(m_windowId);
        if (it != server.x11Clients.end() && it->second == this)
            server.x11Clients.erase(it);
    }

    // While the user resizes the window, a new size is sent only when the
    // client has drawn the previous one (or after kResizePaceMs): X11 has no
    // configure/ack like xdg-shell, and a client re-laying out a 4K window for
    // every pointer motion (Steam with a 1000 Hz mouse got 600 sizes per
    // second) lags far behind. The newest size always wins, the last one is
    // sent when the resize ends.
    static constexpr int kResizePaceMs = 50;

    void configure(int lx, int ly, int w, int h) override {
        if (m_resizing && m_inFlight) {
            double sc = server.xScale;
            m_pending = m_forceSend || !(toX(lx, sc) == m_lastX && toX(ly, sc) == m_lastY &&
                                         toX(w, sc) == m_lastW && toX(h, sc) == m_lastH);
            m_pendX = lx;
            m_pendY = ly;
            m_pendW = w;
            m_pendH = h;
            return;
        }
        send(lx, ly, w, h);
    }
    void scaleChanged() override {
        // the same layout geometry is a different X11 one now
        if (window) {
            m_forceSend = true;
            wlr_box cb = window->contentBox();
            send(cb.x, cb.y, cb.width, cb.height);
        }
        updateShownSize();
    }
    void setResizing(bool on) override {
        if (m_resizing == on)
            return;
        m_resizing = on;
        if (!on) {
            m_inFlight = false;
            stopPaceTimer();
            flushPending();
        }
    }
    // lx, ly, w, h: layout coordinates; m_last*: what X11 got (its pixels)
    void send(int lx_, int ly_, int w_, int h_) {
        m_pending = false;
        double sc = server.xScale;
        int lx = toX(lx_, sc), ly = toX(ly_, sc), w = toX(w_, sc), h = toX(h_, sc);
        if (!m_forceSend && lx == m_lastX && ly == m_lastY && w == m_lastW && h == m_lastH)
            return;
        m_forceSend = false;
        bool resized = w != m_lastW || h != m_lastH;
        if (resized)
            m_lastResizeMs = server.nowMsec();
        XTRACE(m_xs, "configure %d,%d %dx%d", lx, ly, w, h);
        m_lastX = lx;
        m_lastY = ly;
        m_lastW = w;
        m_lastH = h;
        wlr_xwayland_surface_configure(m_xs, static_cast<int16_t>(lx), static_cast<int16_t>(ly),
                                       static_cast<uint16_t>(std::max(1, w)),
                                       static_cast<uint16_t>(std::max(1, h)));
        if (m_resizing && resized) {
            m_inFlight = true;
            if (!m_paceTimer)
                m_paceTimer = wl_event_loop_add_timer(server.loop, [](void *d) -> int {
                    auto *self = static_cast<XwlClient *>(d);
                    self->m_inFlight = false;
                    self->flushPending();
                    return 0;
                }, this);
            wl_event_source_timer_update(m_paceTimer, kResizePaceMs);
        }
    }
    void flushPending() {
        if (m_pending)
            send(m_pendX, m_pendY, m_pendW, m_pendH);
    }
    // the client drew the size we sent last: it may have the next one
    void resizeCommitted() {
        if (!m_inFlight || !m_xs->surface)
            return;
        if (m_xs->surface->current.width != m_lastW || m_xs->surface->current.height != m_lastH)
            return;
        m_inFlight = false;
        wl_event_source_timer_update(m_paceTimer, 0);
        flushPending();
    }
    // The size the surface is shown at: its buffer (X11 pixels) in layout
    // pixels. While it has not drawn the size we just gave it (a resize by
    // the user), its last picture is stretched over the window instead of
    // showing the frame's background around it.
    void updateShownSize() override {
        if (!m_surfaceNode || !m_xs->surface)
            return;
        double sc = server.xScale;
        int bw = m_xs->surface->current.width, bh = m_xs->surface->current.height;
        int w = fromX(bw, sc), h = fromX(bh, sc);
        if (window && window->active() == this && !window->shaded &&
            (bw != toX(window->w, sc) || bh != toX(window->h, sc)) &&
            (server.isMovingOrResizing(window) || server.nowMsec() - m_lastResizeMs < 1000)) {
            w = window->w;
            h = window->h;
        }
        showXwlSurfaceAt(m_surfaceNode, w, h);
    }
    void stopPaceTimer() {
        if (m_paceTimer)
            wl_event_source_remove(m_paceTimer);
        m_paceTimer = nullptr;
        m_inFlight = false;
    }
    void setActivated(bool on) override {
        XTRACE(m_xs, "activate %d", on);
        wlr_xwayland_surface_activate(m_xs, on);
        if (on)
            wlr_xwayland_surface_restack(m_xs, nullptr, XCB_STACK_MODE_ABOVE);
    }
    void setMaximized(bool h, bool v) override { wlr_xwayland_surface_set_maximized(m_xs, h, v); }
    void setFullscreen(bool on) override { wlr_xwayland_surface_set_fullscreen(m_xs, on); }
    void setMinimized(bool on) override { wlr_xwayland_surface_set_minimized(m_xs, on); }
    void sendClose() override { wlr_xwayland_surface_close(m_xs); }

    SizeHints sizeHints() const override {
        SizeHints h;
        if (const xcb_size_hints_t *sh = m_xs->size_hints) {
            // in X11 pixels: to layout pixels
            double sc = server.xScale;
            if (sh->flags & XCB_ICCCM_SIZE_HINT_P_MIN_SIZE) {
                h.minW = std::max(1, fromX(sh->min_width, sc));
                h.minH = std::max(1, fromX(sh->min_height, sc));
            }
            if (sh->flags & XCB_ICCCM_SIZE_HINT_P_MAX_SIZE) {
                h.maxW = sh->max_width > 0 ? std::max(1, fromX(sh->max_width, sc)) : 0;
                h.maxH = sh->max_height > 0 ? std::max(1, fromX(sh->max_height, sc)) : 0;
            }
            if (sh->flags & XCB_ICCCM_SIZE_HINT_P_RESIZE_INC) {
                // an increment below one layout pixel cannot be honoured
                h.incW = std::max(1, fromX(sh->width_inc, sc));
                h.incH = std::max(1, fromX(sh->height_inc, sc));
            }
            if (sh->flags & XCB_ICCCM_SIZE_HINT_BASE_SIZE) {
                h.baseW = std::max(0, fromX(sh->base_width, sc));
                h.baseH = std::max(0, fromX(sh->base_height, sc));
            } else if (sh->flags & XCB_ICCCM_SIZE_HINT_P_MIN_SIZE) {
                h.baseW = h.minW;
                h.baseH = h.minH;
            }
            if (sh->flags & (XCB_ICCCM_SIZE_HINT_US_POSITION | XCB_ICCCM_SIZE_HINT_P_POSITION)) {
                h.hasPosition = true;
                // where it was when mapped: the new frame configures the
                // window to its own corner before the placement asks
                h.x = fromX(m_mapX, sc);
                h.y = fromX(m_mapY, sc);
            }
        }
        return h;
    }
    Client *transientFor() const override {
        if (!m_xs->parent)
            return nullptr;
        return static_cast<Client *>(m_xs->parent->data);
    }
    bool isModal() const override { return m_xs->modal && m_xs->parent; }
    bool wantsAttention() const override { return m_xs->demands_attention || urgencyHint(); }
    void attentionNoticed() override {
        if (m_xs->demands_attention)
            wlr_xwayland_surface_set_demands_attention(m_xs, false);
    }
    bool isDialog() const override {
        return m_xs->modal || m_xs->parent ||
               wlr_xwayland_surface_has_window_type(m_xs, WLR_XWAYLAND_NET_WM_WINDOW_TYPE_DIALOG) ||
               wlr_xwayland_surface_has_window_type(m_xs, WLR_XWAYLAND_NET_WM_WINDOW_TYPE_UTILITY);
    }
    bool isSplash() const override {
        return wlr_xwayland_surface_has_window_type(m_xs, WLR_XWAYLAND_NET_WM_WINDOW_TYPE_SPLASH);
    }
    bool isDock() const override {
        return wlr_xwayland_surface_has_window_type(m_xs, WLR_XWAYLAND_NET_WM_WINDOW_TYPE_DOCK);
    }
    bool wantsDecorations() const override {
        if (isSplash() || isDock())
            return false;
        return !(m_xs->decorations & (WLR_XWAYLAND_SURFACE_DECORATIONS_NO_TITLE |
                                      WLR_XWAYLAND_SURFACE_DECORATIONS_NO_BORDER));
    }
    bool skipTaskbar() const override { return m_xs->skip_taskbar; }
    bool isDockApp() const override {
        // ICCCM: mapped with initial_state WithdrawnState; window managers
        // with a dock (fluxbox' slit, WindowMaker) take these as dock apps
        const xcb_icccm_wm_hints_t *h = m_xs->hints;
        if (!h || !(h->flags & XCB_ICCCM_WM_HINT_STATE) || h->initial_state != XCB_ICCCM_WM_STATE_WITHDRAWN)
            return false;
        // WindowMaker style dock apps draw in their icon window, which would
        // have to be mapped and shown instead: not yet, they stay windows
        return !((h->flags & XCB_ICCCM_WM_HINT_ICON_WINDOW) && h->icon_window);
    }

private:
    void onMap() {
        if (!m_surfaceNode) {
            m_surfaceNode = wlr_scene_surface_create(tree, m_xs->surface);
            // after the scene's commit handler, which sets the buffer size
            m_shownSize.connect(&m_xs->surface->events.commit, [this](void *) { updateShownSize(); });
        }
        m_lastX = m_mapX = m_xs->x;
        m_lastY = m_mapY = m_xs->y;
        m_lastW = m_xs->width;
        m_lastH = m_xs->height;
        XTRACE(m_xs, "map %d,%d %dx%d fullscreen=%d maximized=%d,%d decorations=0x%x", m_xs->x, m_xs->y,
               m_xs->width, m_xs->height, m_xs->fullscreen, m_xs->maximized_horz, m_xs->maximized_vert,
               m_xs->decorations);
        if (server.slit && isDockApp()) {
            mapped = true;
            server.slit->add(this);
            return;
        }
        handleMap();
        if (window) {
            if (m_xs->maximized_horz || m_xs->maximized_vert)
                window->setMaximized(m_xs->maximized_horz, m_xs->maximized_vert);
            if (m_xs->fullscreen)
                window->setFullscreen(true);
            if (m_xs->above)
                window->setLayer(Layer::Top);
            // the focus: Server::addWindow (focusNewWindows, focus protection)
        }
    }
    void onUnmap() {
        if (server.slit && server.slit->has(this)) {
            mapped = false;
            server.slit->remove(this);
        }
        handleUnmap();
        m_shownSize.disconnect();
        if (m_surfaceNode) {
            wlr_scene_node_destroy(&m_surfaceNode->buffer->node);
            m_surfaceNode = nullptr;
        }
    }
    void disconnectAll() {
        stopPaceTimer();
        m_shownSize.disconnect();
        m_associate.disconnect();
        m_dissociate.disconnect();
        m_map.disconnect();
        m_unmap.disconnect();
        m_commit.disconnect();
        m_reqConfigure.disconnect();
        m_reqMove.disconnect();
        m_reqResize.disconnect();
        m_reqMaximize.disconnect();
        m_reqFullscreen.disconnect();
        m_reqMinimize.disconnect();
        m_reqActivate.disconnect();
        m_setHints.disconnect();
        m_reqAttention.disconnect();
        m_reqClose.disconnect();
        m_focusIn.disconnect();
        m_reqSticky.disconnect();
        m_reqShaded.disconnect();
        m_reqAbove.disconnect();
        m_reqBelow.disconnect();
        m_setTitle.disconnect();
        m_setClass.disconnect();
        m_setDecorations.disconnect();
        m_destroy.disconnect();
    }

    wlr_xwayland_surface *m_xs;
    uint32_t m_windowId; // its key in Server::x11Clients
    wlr_scene_surface *m_surfaceNode = nullptr;
    int m_lastX = 0, m_lastY = 0, m_lastW = -1, m_lastH = -1;
    int m_mapX = 0, m_mapY = 0; // the position asked for when mapped
    bool m_resizing = false, m_inFlight = false, m_pending = false, m_forceSend = false;
    int m_pendX = 0, m_pendY = 0, m_pendW = 0, m_pendH = 0;
    wl_event_source *m_paceTimer = nullptr;
    uint32_t m_lastResizeMs = 0;
    Listener m_shownSize;
    Listener m_associate, m_dissociate, m_map, m_unmap, m_commit, m_reqConfigure, m_reqMove,
        m_reqResize, m_reqMaximize, m_reqFullscreen, m_reqMinimize, m_reqActivate, m_reqClose,
        m_reqSticky, m_reqShaded, m_reqAbove, m_reqBelow, m_setTitle, m_setClass,
        m_setDecorations, m_destroy, m_focusIn, m_setHints, m_reqAttention;
    bool m_lastUrgency = false;
    bool urgencyHint() const { return m_xs->hints && (m_xs->hints->flags & XCB_ICCCM_WM_HINT_X_URGENCY); }
};

} // namespace

Client *createXwaylandClient(Server &s, wlr_xwayland_surface *xs) {
    if (xs->override_redirect) {
        new Unmanaged(s, xs);
        return nullptr;
    }
    return new XwlClient(s, xs);
}

} // namespace fbwl
