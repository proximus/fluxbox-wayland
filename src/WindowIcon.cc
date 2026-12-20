// WindowIcon.cc - where window icons come from: the icon theme setting,
// xdg-toplevel-icon-v1 for Wayland clients and _NET_WM_ICON for X11 ones.
// (Client::icon picks one and falls back to the icon theme by app id.)
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Client.hh"
#include "IconTheme.hh"
#include "Server.hh"
#include "StringUtil.hh"

#include <gio/gio.h>

namespace fbwl {

const std::string &Server::iconTheme() {
    if (m_iconThemeRead)
        return m_iconTheme;
    m_iconThemeRead = true;
    m_iconTheme = config.str("session.iconTheme");
    if (m_iconTheme.empty()) {
        // GNOME's setting (also what GTK uses on Wayland)
        if (GSettingsSchemaSource *src = g_settings_schema_source_get_default()) {
            if (GSettingsSchema *schema = g_settings_schema_source_lookup(src, "org.gnome.desktop.interface", TRUE)) {
                if (g_settings_schema_has_key(schema, "icon-theme")) {
                    GSettings *gs = g_settings_new_full(schema, nullptr, nullptr);
                    gchar *t = g_settings_get_string(gs, "icon-theme");
                    if (t)
                        m_iconTheme = t;
                    g_free(t);
                    g_object_unref(gs);
                }
                g_settings_schema_unref(schema);
            }
        }
    }
    if (m_iconTheme.empty()) {
        // GTK's settings.ini
        bool ok = false;
        std::string home = getenv("HOME") ? getenv("HOME") : "";
        std::string text = readFile(home + "/.config/gtk-3.0/settings.ini", &ok);
        for (const auto &line : split(text, '\n')) {
            size_t eq = line.find('=');
            if (eq != std::string::npos && trim(line.substr(0, eq)) == "gtk-icon-theme-name")
                m_iconTheme = trim(line.substr(eq + 1));
        }
    }
    if (m_iconTheme.empty())
        m_iconTheme = "hicolor";
    return m_iconTheme;
}

void Server::windowIconsReconfigured() {
    // the theme setting and the installed applications may have changed
    m_iconThemeRead = false;
    clearDesktopEntryCache();
    ++iconGeneration;
}

// --- xdg-toplevel-icon-v1 ----------------------------------------------------

// a copy of an icon buffer (wl_shm ARGB8888 is premultiplied like cairo)
static SurfacePtr copyIconBuffer(wlr_buffer *buf) {
    void *data = nullptr;
    uint32_t fmt = 0;
    size_t stride = 0;
    if (!buf || !wlr_buffer_begin_data_ptr_access(buf, WLR_BUFFER_DATA_PTR_ACCESS_READ, &data, &fmt, &stride))
        return nullptr;
    SurfacePtr s;
    int w = buf->width, h = buf->height;
    if (w > 0 && h > 0 && w <= 1024 && h <= 1024 && stride >= size_t(w) * 4 &&
        (fmt == DRM_FORMAT_ARGB8888 || fmt == DRM_FORMAT_XRGB8888)) {
        s.reset(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h));
        if (cairo_surface_status(s.get()) == CAIRO_STATUS_SUCCESS) {
            cairo_surface_flush(s.get());
            unsigned char *dst = cairo_image_surface_get_data(s.get());
            int ds = cairo_image_surface_get_stride(s.get());
            for (int y = 0; y < h; ++y) {
                auto *dp = reinterpret_cast<uint32_t *>(dst + size_t(y) * ds);
                memcpy(dp, static_cast<const unsigned char *>(data) + size_t(y) * stride, size_t(w) * 4);
                if (fmt == DRM_FORMAT_XRGB8888)
                    for (int x = 0; x < w; ++x)
                        dp[x] |= 0xff000000u;
            }
            cairo_surface_mark_dirty(s.get());
        } else {
            s.reset();
        }
    }
    wlr_buffer_end_data_ptr_access(buf);
    return s;
}

void Server::initWindowIcons() {
    m_toplevelIconMgr = wlr_xdg_toplevel_icon_manager_v1_create(display, 1);
    if (!m_toplevelIconMgr)
        return;
    // what the toolbar, titlebars and menus show (also at scale 2)
    int sizes[] = {16, 24, 32, 48, 64};
    wlr_xdg_toplevel_icon_manager_v1_set_sizes(m_toplevelIconMgr, sizes, sizeof sizes / sizeof sizes[0]);
    m_setToplevelIcon.connect(&m_toplevelIconMgr->events.set_icon, [this](void *d) {
        auto *ev = static_cast<wlr_xdg_toplevel_icon_manager_v1_set_icon_event *>(d);
        Client *c = ev->toplevel && ev->toplevel->base->surface
                        ? static_cast<Client *>(ev->toplevel->base->surface->data)
                        : nullptr;
        if (!c)
            return;
        std::string name;
        std::vector<SurfacePtr> images;
        if (wlr_xdg_toplevel_icon_v1 *icon = ev->icon) {
            if (icon->name)
                name = icon->name;
            wlr_xdg_toplevel_icon_v1_buffer *b;
            wl_list_for_each(b, &icon->buffers, link) {
                if (images.size() >= 16)
                    break;
                if (SurfacePtr s = copyIconBuffer(b->buffer))
                    images.push_back(std::move(s));
            }
        }
        c->setIcon(std::move(name), std::move(images));
    });
}

// --- _NET_WM_ICON ------------------------------------------------------------

// wlroots reads X11 properties synchronously in its X11 event handling, and
// so do we, from there: replies it reads while we wait are handled by the
// same loop. (Elsewhere, events read while waiting would stay unhandled
// until the next ones arrive.) wlroots has no signal for _NET_WM_ICON; its
// user event handler sees all events.

static bool x11Event(wlr_xwayland *xwl, xcb_generic_event_t *ev) {
    auto *s = static_cast<Server *>(xwl->data);
    if (s && (ev->response_type & 0x7f) == XCB_PROPERTY_NOTIFY) {
        auto *pn = reinterpret_cast<xcb_property_notify_event_t *>(ev);
        if (pn->atom && pn->atom == s->x11IconAtom())
            s->fetchX11Icon(pn->window);
        // wlroots handles the event as well (it ignores this property)
    }
    return false;
}

void Server::initX11Icons() {
    xcb_connection_t *conn = wlr_xwayland_get_xwm_connection(xwayland);
    if (!conn)
        return;
    // Only the request here: "ready" is not inside wlroots' X11 event
    // handling, and waiting for the reply would read the first X11
    // clients' events into xcb's queue, where wlroots' event loop does not
    // see them (the socket is not readable for queued events) until more
    // arrive. The reply is read the first time the atom is needed, from
    // wlroots' event handling (x11IconAtom).
    static const char name[] = "_NET_WM_ICON";
    netWmIconAtom = 0;
    m_netWmIconCookie = xcb_intern_atom(conn, 0, sizeof name - 1, name);
    m_netWmIconPending = true;
    xcb_flush(conn);
    xwayland->data = this;
    xwayland->user_event_handler = x11Event;
}

uint32_t Server::x11IconAtom() {
    if (m_netWmIconPending) {
        m_netWmIconPending = false;
        if (xcb_connection_t *conn = xwayland ? wlr_xwayland_get_xwm_connection(xwayland) : nullptr) {
            xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(conn, m_netWmIconCookie, nullptr);
            netWmIconAtom = r ? r->atom : 0;
            free(r);
        }
    }
    return netWmIconAtom;
}

void Server::fetchX11Icon(uint32_t window) {
    auto it = x11Clients.find(window);
    if (it == x11Clients.end() || !xwayland || !x11IconAtom())
        return;
    xcb_connection_t *conn = wlr_xwayland_get_xwm_connection(xwayland);
    if (!conn)
        return;
    // up to 4 MB: a 1024x1024 icon and the usual smaller sizes
    const uint32_t max_longs = 1u << 20;
    xcb_get_property_cookie_t ck = xcb_get_property(conn, 0, window, netWmIconAtom, XCB_ATOM_CARDINAL, 0, max_longs);
    xcb_get_property_reply_t *r = xcb_get_property_reply(conn, ck, nullptr);
    std::vector<SurfacePtr> images;
    if (r && r->format == 32 && r->type == XCB_ATOM_CARDINAL) {
        int len = xcb_get_property_value_length(r);
        if (len > 0)
            images = parseNetWmIcon(static_cast<const uint32_t *>(xcb_get_property_value(r)), size_t(len) / 4);
    }
    free(r);
    // (events read while waiting are only queued: the client is still there)
    it->second->setIcon({}, std::move(images));
}

} // namespace fbwl
