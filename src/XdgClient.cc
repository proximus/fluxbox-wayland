// XdgClient.cc - xdg-shell toplevels and popups.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Client.hh"
#include "Output.hh"
#include "Server.hh"
#include "Window.hh"

namespace fbwl {

namespace {

class XdgClient : public Client {
public:
    XdgClient(Server &s, wlr_xdg_toplevel *t) : Client(s), m_top(t) {
        tree = wlr_scene_xdg_surface_create(s.stagingTree, t->base);
        t->base->data = tree;
        t->base->surface->data = this;
        tree->node.data = nullptr;

        wlr_surface *surf = t->base->surface;
        m_map.connect(&surf->events.map, [this](void *) {
            handleMap();
            if (window)
                server.focusWindow(window, true);
        });
        m_unmap.connect(&surf->events.unmap, [this](void *) { handleUnmap(); });
        m_commit.connect(&surf->events.commit, [this](void *) {
            if (m_top->base->initial_commit) {
                // let the client pick its size, but tell it we decorate
                wlr_xdg_toplevel_set_size(m_top, 0, 0);
                wlr_xdg_toplevel_set_wm_capabilities(
                    m_top, WLR_XDG_TOPLEVEL_WM_CAPABILITIES_WINDOW_MENU |
                               WLR_XDG_TOPLEVEL_WM_CAPABILITIES_MAXIMIZE |
                               WLR_XDG_TOPLEVEL_WM_CAPABILITIES_FULLSCREEN |
                               WLR_XDG_TOPLEVEL_WM_CAPABILITIES_MINIMIZE);
                if (m_deco)
                    wlr_xdg_toplevel_decoration_v1_set_mode(m_deco, decoMode());
                return;
            }
            handleCommit();
        });
        m_destroy.connect(&t->events.destroy, [this](void *) {
            m_map.disconnect();
            m_unmap.disconnect();
            m_commit.disconnect();
            m_destroy.disconnect();
            m_title.disconnect();
            m_appid.disconnect();
            m_reqMove.disconnect();
            m_reqResize.disconnect();
            m_reqMax.disconnect();
            m_reqFull.disconnect();
            m_reqMin.disconnect();
            m_reqMenu.disconnect();
            m_setParent.disconnect();
            m_decoDestroy.disconnect();
            m_decoMode.disconnect();
            handleDestroy();
        });
        m_title.connect(&t->events.set_title, [this](void *) { handleTitleChange(); });
        m_appid.connect(&t->events.set_app_id, [this](void *) { handleTitleChange(); });
        m_reqMove.connect(&t->events.request_move, [this](void *) { handleRequestMove(); });
        m_reqResize.connect(&t->events.request_resize, [this](void *data) {
            auto *ev = static_cast<wlr_xdg_toplevel_resize_event *>(data);
            handleRequestResize(ev->edges);
        });
        m_reqMax.connect(&t->events.request_maximize, [this](void *) {
            if (!m_top->base->initialized)
                return;
            bool want = m_top->requested.maximized;
            if (window)
                handleRequestMaximize(want, want, false);
            else
                wlr_xdg_surface_schedule_configure(m_top->base);
        });
        m_reqFull.connect(&t->events.request_fullscreen, [this](void *) {
            if (!m_top->base->initialized)
                return;
            if (window)
                handleRequestFullscreen(m_top->requested.fullscreen);
            else
                wlr_xdg_surface_schedule_configure(m_top->base);
        });
        m_reqMin.connect(&t->events.request_minimize, [this](void *) { handleRequestMinimize(true); });
        m_reqMenu.connect(&t->events.request_show_window_menu, [this](void *data) {
            auto *ev = static_cast<wlr_xdg_toplevel_show_window_menu_event *>(data);
            if (window) {
                wlr_box cb = window->contentBox();
                server.showWindowMenu(window, cb.x + ev->x, cb.y + ev->y, false);
            }
        });
        m_setParent.connect(&t->events.set_parent, [this](void *) {
            if (window)
                server.restack();
        });
    }

    Kind kind() const override { return Kind::Xdg; }
    wlr_surface *surface() const override { return m_top->base->surface; }
    std::string title() const override { return m_top->title ? m_top->title : ""; }
    std::string appId() const override { return m_top->app_id ? m_top->app_id : ""; }
    std::string instanceName() const override { return appId(); }
    std::string className() const override { return appId(); }
    pid_t pid() const override {
        pid_t p = 0;
        wl_client_get_credentials(m_top->base->client->client, &p, nullptr, nullptr);
        return p;
    }
    int width() const override { return m_top->base->geometry.width; }
    int height() const override { return m_top->base->geometry.height; }
    void configure(int, int, int w, int h) override {
        if (!m_top->base->initialized)
            return;
        if (m_top->scheduled.width == w && m_top->scheduled.height == h &&
            m_top->current.width == w && m_top->current.height == h)
            return;
        wlr_xdg_toplevel_set_size(m_top, w, h);
    }
    void setActivated(bool on) override {
        if (m_top->base->initialized)
            wlr_xdg_toplevel_set_activated(m_top, on);
    }
    void setMaximized(bool h, bool v) override {
        if (m_top->base->initialized)
            wlr_xdg_toplevel_set_maximized(m_top, h && v);
    }
    void setFullscreen(bool on) override {
        if (m_top->base->initialized)
            wlr_xdg_toplevel_set_fullscreen(m_top, on);
    }
    void setResizing(bool on) override {
        if (m_top->base->initialized)
            wlr_xdg_toplevel_set_resizing(m_top, on);
    }
    void setTiled(uint32_t edges) override {
        if (m_top->base->initialized && wl_resource_get_version(m_top->resource) >= 2)
            wlr_xdg_toplevel_set_tiled(m_top, edges);
    }
    void setMinimized(bool) override {}
    void sendClose() override { wlr_xdg_toplevel_send_close(m_top); }

    SizeHints sizeHints() const override {
        SizeHints h;
        h.minW = std::max(1, m_top->current.min_width);
        h.minH = std::max(1, m_top->current.min_height);
        h.maxW = m_top->current.max_width;
        h.maxH = m_top->current.max_height;
        return h;
    }
    Client *transientFor() const override {
        if (!m_top->parent)
            return nullptr;
        return static_cast<Client *>(m_top->parent->base->surface->data);
    }
    bool isDialog() const override {
        const auto &c = m_top->current;
        return m_top->parent || (c.min_width > 0 && c.min_width == c.max_width &&
                                 c.min_height > 0 && c.min_height == c.max_height);
    }
    bool wantsDecorations() const override { return !m_clientSide && !m_kdeClientSide; }

    // Inside our frame show only the window part of the main surface, not
    // a shadow the client draws around it. Not with wlroots' subsurface
    // clip: a subsurface it hides completely (Firefox keeps one at
    // -200,-200) never gets the explicit sync release of its buffers in
    // wlroots 0.19, and Firefox froze waiting for them (on NVIDIA). Only the
    // main surface is cropped; called after every commit (wlroots resets
    // the buffer's source box and size on commits).
    void clipToGeometry(bool on) override {
        wlr_scene_buffer *b = mainBuffer();
        if (!b)
            return;
        b->point_accepts_input = cropPointAcceptsInput;
        wlr_surface *s = m_top->base->surface;
        const wlr_box &g = m_top->base->geometry;
        int sw = s->current.width, sh = s->current.height;
        bool margin = g.x > 0 || g.y > 0 || sw > g.x + g.width || sh > g.y + g.height;
        wlr_box full = {0, 0, sw, sh}, c;
        on = on && margin && g.width > 0 && g.height > 0 && sw > 0 && sh > 0 &&
             s->current.transform == WL_OUTPUT_TRANSFORM_NORMAL && wlr_box_intersection(&c, &g, &full);
        wlr_fbox src;
        wlr_surface_get_buffer_source_box(s, &src);
        if (!on) {
            if (m_clipped) { // back to what wlroots shows
                wlr_scene_node_set_position(&b->node, 0, 0);
                wlr_scene_buffer_set_source_box(b, &src);
                wlr_scene_buffer_set_dest_size(b, sw, sh);
                wlr_scene_buffer_set_opaque_region(b, &s->opaque_region);
                m_clipped = false;
            }
            return;
        }
        m_clipped = true;
        double fx = src.width / sw, fy = src.height / sh;
        wlr_fbox crop = {src.x + c.x * fx, src.y + c.y * fy, c.width * fx, c.height * fy};
        wlr_scene_buffer_set_source_box(b, &crop);
        wlr_scene_buffer_set_dest_size(b, c.width, c.height);
        wlr_scene_node_set_position(&b->node, c.x, c.y);
        pixman_region32_t opaque;
        pixman_region32_init(&opaque);
        pixman_region32_copy(&opaque, &s->opaque_region);
        pixman_region32_translate(&opaque, -c.x, -c.y);
        pixman_region32_intersect_rect(&opaque, &opaque, 0, 0, c.width, c.height);
        wlr_scene_buffer_set_opaque_region(b, &opaque);
        pixman_region32_fini(&opaque);
    }

    // the scene buffer showing the toplevel's own surface
    wlr_scene_buffer *mainBuffer() const {
        // wlr_scene_xdg_surface_create put the surface tree first in our tree
        if (!tree || wl_list_empty(&tree->children))
            return nullptr;
        wlr_scene_node *surfaces = wl_container_of(tree->children.next, surfaces, link);
        if (surfaces->type != WLR_SCENE_NODE_TREE)
            return nullptr;
        wlr_scene_node *n;
        wl_list_for_each(n, &wlr_scene_tree_from_node(surfaces)->children, link) {
            if (n->type != WLR_SCENE_NODE_BUFFER)
                continue;
            wlr_scene_buffer *b = wlr_scene_buffer_from_node(n);
            wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(b);
            if (ss && ss->surface == m_top->base->surface)
                return b;
        }
        return nullptr;
    }
    // input on a cropped main surface: the node starts at the crop
    static bool cropPointAcceptsInput(wlr_scene_buffer *b, double *sx, double *sy) {
        wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(b);
        if (!ss)
            return false;
        *sx += b->node.x;
        *sy += b->node.y;
        return wlr_surface_point_accepts_input(ss->surface, *sx, *sy);
    }

    // KDE server-decoration protocol (GTK3, Firefox): an app with its own
    // titlebar (a header bar, Firefox' tabs in the titlebar) draws it
    // whatever we answer, so it is left undecorated like an X11 app that
    // asks for no decorations; apps that ask for server side get the frame
    void setKdeClientSide(bool on) {
        if (on == m_kdeClientSide)
            return;
        m_kdeClientSide = on;
        if (window)
            window->setDeco(on ? DECO_NONE : window->deco == DECO_NONE ? DECO_NORMAL : window->deco);
    }

    void setDecoration(wlr_xdg_toplevel_decoration_v1 *d) {
        m_deco = d;
        m_decoDestroy.connect(&d->events.destroy, [this](void *) {
            m_deco = nullptr;
            m_decoDestroy.disconnect();
            m_decoMode.disconnect();
        });
        m_decoMode.connect(&d->events.request_mode, [this](void *) {
            // fluxbox decorates everything unless the client insists
            m_clientSide = m_deco->requested_mode == WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE &&
                           getenv("FBWL_ALLOW_CSD");
            if (m_top->base->initialized)
                wlr_xdg_toplevel_decoration_v1_set_mode(m_deco, decoMode());
            if (window)
                window->setDeco(m_clientSide ? DECO_NONE : window->deco == DECO_NONE ? DECO_NORMAL : window->deco);
        });
        if (m_top->base->initialized)
            wlr_xdg_toplevel_decoration_v1_set_mode(m_deco, decoMode());
    }

private:
    wlr_xdg_toplevel_decoration_v1_mode decoMode() const {
        return m_clientSide ? WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE
                            : WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE;
    }

    wlr_xdg_toplevel *m_top;
    wlr_xdg_toplevel_decoration_v1 *m_deco = nullptr;
    bool m_clientSide = false, m_kdeClientSide = false;
    bool m_clipped = false;
    Listener m_map, m_unmap, m_commit, m_destroy, m_title, m_appid, m_reqMove, m_reqResize, m_reqMax,
        m_reqFull, m_reqMin, m_reqMenu, m_setParent, m_decoDestroy, m_decoMode;
};

// Popups are owned by their parent's scene tree and only need to be kept on
// screen.
class XdgPopup {
public:
    XdgPopup(Server &s, wlr_xdg_popup *p) : m_server(s), m_popup(p) {
        m_commit.connect(&p->base->surface->events.commit, [this](void *) {
            if (m_popup->base->initial_commit)
                unconstrain();
        });
        m_reposition.connect(&p->events.reposition, [this](void *) { unconstrain(); });
        m_destroy.connect(&p->events.destroy, [this](void *) { delete this; });
    }

private:
    void unconstrain() {
        wlr_scene_tree *tree = static_cast<wlr_scene_tree *>(m_popup->base->data);
        if (!tree) {
            wlr_xdg_surface_schedule_configure(m_popup->base);
            return;
        }
        // the popup's parent position in layout coordinates
        wlr_scene_tree *parent_tree = tree->node.parent;
        int lx = 0, ly = 0;
        wlr_scene_node_coords(&parent_tree->node, &lx, &ly);
        Output *o = m_server.outputAt(lx, ly);
        if (!o)
            o = m_server.primaryOutput();
        if (!o) {
            wlr_xdg_surface_schedule_configure(m_popup->base);
            return;
        }
        wlr_box box = o->box;
        box.x -= lx;
        box.y -= ly;
        wlr_xdg_popup_unconstrain_from_box(m_popup, &box);
    }

    Server &m_server;
    wlr_xdg_popup *m_popup;
    Listener m_commit, m_reposition, m_destroy;
};

// follows one KDE server decoration object and tells its toplevel
class KdeDecoration {
public:
    explicit KdeDecoration(wlr_server_decoration *d) : m_deco(d) {
        m_mode.connect(&d->events.mode, [this](void *) { apply(); });
        m_destroy.connect(&d->events.destroy, [this](void *) { delete this; });
        apply();
    }
    void apply() {
        wlr_xdg_toplevel *t = wlr_xdg_toplevel_try_from_wlr_surface(m_deco->surface);
        if (auto *c = t ? static_cast<XdgClient *>(t->base->surface->data) : nullptr)
            c->setKdeClientSide(m_deco->mode == WLR_SERVER_DECORATION_MANAGER_MODE_CLIENT);
    }

private:
    wlr_server_decoration *m_deco;
    Listener m_mode, m_destroy;
};

} // namespace

void watchKdeDecoration(wlr_server_decoration *d) { new KdeDecoration(d); }

Client *createXdgClient(Server &s, wlr_xdg_toplevel *t) {
    auto *c = new XdgClient(s, t);
    // the app may have asked for its decoration mode before the toplevel existed
    if (s.kdeDecoMgr) {
        wlr_server_decoration *d;
        wl_list_for_each(d, &s.kdeDecoMgr->decorations, link) {
            if (d->surface == t->base->surface)
                c->setKdeClientSide(d->mode == WLR_SERVER_DECORATION_MANAGER_MODE_CLIENT);
        }
    }
    return c;
}

void createXdgPopup(Server &s, wlr_xdg_popup *p, wlr_scene_tree *parent_tree) {
    if (parent_tree)
        p->base->data = wlr_scene_xdg_surface_create(parent_tree, p->base);
    new XdgPopup(s, p);
}

void setXdgDecoration(Client *c, wlr_xdg_toplevel_decoration_v1 *d) {
    if (c && c->kind() == Client::Kind::Xdg)
        static_cast<XdgClient *>(c)->setDecoration(d);
}

} // namespace fbwl
