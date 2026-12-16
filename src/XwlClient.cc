// XwlClient.cc - X11 clients through XWayland.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Client.hh"
#include "Output.hh"
#include "Server.hh"
#include "Window.hh"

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

// Override redirect windows (menus, tooltips, ...) are shown as is.
class Unmanaged {
public:
    Unmanaged(Server &s, wlr_xwayland_surface *xs) : m_server(s), m_xs(xs) {
        m_tag = {NodeTag::Unmanaged, this};
        m_associate.connect(&xs->events.associate, [this](void *) {
            m_map.connect(&m_xs->surface->events.map, [this](void *) { onMap(); });
            m_unmap.connect(&m_xs->surface->events.unmap, [this](void *) { onUnmap(); });
        });
        m_dissociate.connect(&xs->events.dissociate, [this](void *) {
            m_map.disconnect();
            m_unmap.disconnect();
        });
        m_reqConfigure.connect(&xs->events.request_configure, [this](void *data) {
            auto *ev = static_cast<wlr_xwayland_surface_configure_event *>(data);
            wlr_xwayland_surface_configure(m_xs, ev->x, ev->y, ev->width, ev->height);
        });
        m_setGeometry.connect(&xs->events.set_geometry, [this](void *) {
            if (m_tree)
                wlr_scene_node_set_position(&m_tree->node, m_xs->x, m_xs->y);
        });
        m_destroy.connect(&xs->events.destroy, [this](void *) {
            onUnmap();
            m_server.unmanaged.remove(this);
            delete this;
        });
        s.unmanaged.push_back(this);
    }

    wlr_xwayland_surface *xsurface() const { return m_xs; }

private:
    void onMap() {
        if (m_tree)
            return;
        m_tree = wlr_scene_tree_create(m_server.unmanagedTree);
        m_tree->node.data = &m_tag;
        wlr_scene_surface_create(m_tree, m_xs->surface);
        wlr_scene_node_set_position(&m_tree->node, m_xs->x, m_xs->y);
        if (wlr_xwayland_surface_override_redirect_wants_focus(m_xs))
            m_server.setKeyboardFocus(m_xs->surface);
    }
    void onUnmap() {
        if (!m_tree)
            return;
        wlr_scene_node_destroy(&m_tree->node);
        m_tree = nullptr;
        if (m_xs->surface && m_server.seat->keyboard_state.focused_surface == m_xs->surface) {
            // give focus back to the focused window
            if (m_server.focused)
                m_server.focusWindow(m_server.focused);
        }
    }

    Server &m_server;
    wlr_xwayland_surface *m_xs;
    wlr_scene_tree *m_tree = nullptr;
    NodeTag m_tag;
    Listener m_associate, m_dissociate, m_map, m_unmap, m_reqConfigure, m_setGeometry, m_destroy;
};

namespace {

class XwlClient : public Client {
public:
    XwlClient(Server &s, wlr_xwayland_surface *xs) : Client(s), m_xs(xs) {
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
            if (!window) {
                wlr_xwayland_surface_configure(m_xs, ev->x, ev->y, ev->width, ev->height);
                return;
            }
            // honour size changes, keep fluxbox' idea of the position
            // unless the app asked for a move explicitly
            wlr_box cb = window->contentBox();
            int nx = window->x, ny = window->y;
            if (ev->mask & (XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y)) {
                nx = ev->x - window->frame->left;
                ny = ev->y - window->frame->top;
            }
            int nw = (ev->mask & XCB_CONFIG_WINDOW_WIDTH) ? ev->width : cb.width;
            int nh = (ev->mask & XCB_CONFIG_WINDOW_HEIGHT) ? ev->height : cb.height;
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
            handleRequestMaximize(m_xs->maximized_horz, m_xs->maximized_vert, true);
        });
        m_reqFullscreen.connect(&xs->events.request_fullscreen, [this](void *) {
            handleRequestFullscreen(m_xs->fullscreen);
        });
        m_reqMinimize.connect(&xs->events.request_minimize, [this](void *data) {
            auto *ev = static_cast<wlr_xwayland_minimize_event *>(data);
            handleRequestMinimize(ev->minimize);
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
            handleDestroy();
        });
    }

    Kind kind() const override { return Kind::Xwayland; }
    wlr_surface *surface() const override { return m_xs->surface; }
    std::string title() const override { return m_xs->title ? m_xs->title : ""; }
    std::string appId() const override { return m_xs->class_ ? m_xs->class_ : ""; }
    std::string instanceName() const override { return m_xs->instance ? m_xs->instance : ""; }
    std::string className() const override { return appId(); }
    std::string role() const override { return m_xs->role ? m_xs->role : ""; }
    pid_t pid() const override { return m_xs->pid; }
    int width() const override { return m_xs->width; }
    int height() const override { return m_xs->height; }

    ~XwlClient() override { stopPaceTimer(); }

    // While the user resizes the window, a new size is sent only when the
    // client has drawn the previous one (or after kResizePaceMs): X11 has no
    // configure/ack like xdg-shell, and a client re-laying out a 4K window for
    // every pointer motion (Steam with a 1000 Hz mouse got 600 sizes per
    // second) lags far behind. The newest size always wins, the last one is
    // sent when the resize ends.
    static constexpr int kResizePaceMs = 50;

    void configure(int lx, int ly, int w, int h) override {
        if (m_resizing && m_inFlight) {
            m_pending = m_forceSend || !(lx == m_lastX && ly == m_lastY && w == m_lastW && h == m_lastH);
            m_pendX = lx;
            m_pendY = ly;
            m_pendW = w;
            m_pendH = h;
            return;
        }
        send(lx, ly, w, h);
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
    void send(int lx, int ly, int w, int h) {
        m_pending = false;
        if (!m_forceSend && lx == m_lastX && ly == m_lastY && w == m_lastW && h == m_lastH)
            return;
        m_forceSend = false;
        bool resized = w != m_lastW || h != m_lastH;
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
            if (sh->flags & XCB_ICCCM_SIZE_HINT_P_MIN_SIZE) {
                h.minW = std::max(1, int(sh->min_width));
                h.minH = std::max(1, int(sh->min_height));
            }
            if (sh->flags & XCB_ICCCM_SIZE_HINT_P_MAX_SIZE) {
                h.maxW = sh->max_width > 0 ? sh->max_width : 0;
                h.maxH = sh->max_height > 0 ? sh->max_height : 0;
            }
            if (sh->flags & XCB_ICCCM_SIZE_HINT_P_RESIZE_INC) {
                h.incW = std::max(1, int(sh->width_inc));
                h.incH = std::max(1, int(sh->height_inc));
            }
            if (sh->flags & XCB_ICCCM_SIZE_HINT_BASE_SIZE) {
                h.baseW = std::max(0, int(sh->base_width));
                h.baseH = std::max(0, int(sh->base_height));
            } else if (sh->flags & XCB_ICCCM_SIZE_HINT_P_MIN_SIZE) {
                h.baseW = h.minW;
                h.baseH = h.minH;
            }
            if (sh->flags & (XCB_ICCCM_SIZE_HINT_US_POSITION | XCB_ICCCM_SIZE_HINT_P_POSITION)) {
                h.hasPosition = true;
                h.x = m_xs->x;
                h.y = m_xs->y;
            }
        }
        return h;
    }
    Client *transientFor() const override {
        if (!m_xs->parent)
            return nullptr;
        return static_cast<Client *>(m_xs->parent->data);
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

private:
    void onMap() {
        if (!m_surfaceNode)
            m_surfaceNode = wlr_scene_surface_create(tree, m_xs->surface);
        m_lastX = m_xs->x;
        m_lastY = m_xs->y;
        m_lastW = m_xs->width;
        m_lastH = m_xs->height;
        handleMap();
        if (window) {
            if (m_xs->maximized_horz || m_xs->maximized_vert)
                window->setMaximized(m_xs->maximized_horz, m_xs->maximized_vert);
            if (m_xs->fullscreen)
                window->setFullscreen(true);
            if (m_xs->above)
                window->setLayer(Layer::Top);
            wlr_xwayland_icccm_input_model model = wlr_xwayland_surface_icccm_input_model(m_xs);
            if (model != WLR_ICCCM_INPUT_MODEL_NONE)
                server.focusWindow(window, true);
        }
    }
    void onUnmap() {
        handleUnmap();
        if (m_surfaceNode) {
            wlr_scene_node_destroy(&m_surfaceNode->buffer->node);
            m_surfaceNode = nullptr;
        }
    }
    void disconnectAll() {
        stopPaceTimer();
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
    wlr_scene_surface *m_surfaceNode = nullptr;
    int m_lastX = 0, m_lastY = 0, m_lastW = -1, m_lastH = -1;
    bool m_resizing = false, m_inFlight = false, m_pending = false, m_forceSend = false;
    int m_pendX = 0, m_pendY = 0, m_pendW = 0, m_pendH = 0;
    wl_event_source *m_paceTimer = nullptr;
    Listener m_associate, m_dissociate, m_map, m_unmap, m_commit, m_reqConfigure, m_reqMove,
        m_reqResize, m_reqMaximize, m_reqFullscreen, m_reqMinimize, m_reqActivate, m_reqClose,
        m_reqSticky, m_reqShaded, m_reqAbove, m_reqBelow, m_setTitle, m_setClass,
        m_setDecorations, m_destroy, m_focusIn;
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
