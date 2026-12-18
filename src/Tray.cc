// Tray.cc - the system tray (StatusNotifierWatcher/Host, dbusmenu).
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Tray.hh"
#include "IconTheme.hh"
#include "Menu.hh"
#include "Server.hh"
#include "StringUtil.hh"
#include "Toolbar.hh"

#include <gio/gio.h>
#include <systemd/sd-bus.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <poll.h>
#include <functional>
#include <sstream>
#include <unistd.h>

namespace fbwl {

namespace {

const char *const kWatcherName = "org.kde.StatusNotifierWatcher";
const char *const kWatcherPath = "/StatusNotifierWatcher";
const char *const kItemIface = "org.kde.StatusNotifierItem";
const char *const kMenuIface = "com.canonical.dbusmenu";

const char *const kWatcherXml =
    "<!DOCTYPE node PUBLIC \"-//freedesktop//DTD D-BUS Object Introspection 1.0//EN\"\n"
    " \"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd\">\n"
    "<node>\n"
    " <interface name=\"org.kde.StatusNotifierWatcher\">\n"
    "  <method name=\"RegisterStatusNotifierItem\"><arg name=\"service\" type=\"s\" direction=\"in\"/></method>\n"
    "  <method name=\"RegisterStatusNotifierHost\"><arg name=\"service\" type=\"s\" direction=\"in\"/></method>\n"
    "  <property name=\"RegisteredStatusNotifierItems\" type=\"as\" access=\"read\"/>\n"
    "  <property name=\"IsStatusNotifierHostRegistered\" type=\"b\" access=\"read\"/>\n"
    "  <property name=\"ProtocolVersion\" type=\"i\" access=\"read\"/>\n"
    "  <signal name=\"StatusNotifierItemRegistered\"><arg type=\"s\"/></signal>\n"
    "  <signal name=\"StatusNotifierItemUnregistered\"><arg type=\"s\"/></signal>\n"
    "  <signal name=\"StatusNotifierHostRegistered\"/>\n"
    " </interface>\n"
    " <interface name=\"org.freedesktop.DBus.Properties\">\n"
    "  <method name=\"Get\"><arg type=\"s\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/>"
    "<arg type=\"v\" direction=\"out\"/></method>\n"
    "  <method name=\"GetAll\"><arg type=\"s\" direction=\"in\"/><arg type=\"a{sv}\" direction=\"out\"/></method>\n"
    " </interface>\n"
    " <interface name=\"org.freedesktop.DBus.Introspectable\">\n"
    "  <method name=\"Introspect\"><arg type=\"s\" direction=\"out\"/></method>\n"
    " </interface>\n"
    "</node>\n";

// The context of an asynchronous call or a match: the tray and the key of
// the item it is about. The item is looked up when the reply comes (it may
// be gone); freed by sd-bus' destroy callback, whatever happens first.
struct Ctx {
    Tray *tray;
    std::string key;
    int x = 0, y = 0;
    bool flag = false;
};

void destroyCtx(void *p) { delete static_cast<Ctx *>(p); }

// sd-bus calls with a Ctx: floating slots unless `slot` is given
template <typename... Args>
int callAsync(sd_bus *bus, sd_bus_slot **slot, Ctx *ctx, const std::string &dest, const std::string &path,
              const char *iface, const char *member, sd_bus_message_handler_t cb, const char *types, Args... args) {
    sd_bus_slot *s = nullptr;
    int r = sd_bus_call_method_async(bus, &s, dest.c_str(), path.c_str(), iface, member, cb, ctx, types, args...);
    if (r < 0) {
        delete ctx;
        return r;
    }
    sd_bus_slot_set_destroy_callback(s, destroyCtx);
    if (slot) {
        *slot = s;
    } else {
        // owned by the bus from now on (it takes a reference): drop ours
        sd_bus_slot_set_floating(s, 1);
        sd_bus_slot_unref(s);
    }
    return r;
}

// ARGB32 in network byte order (the tray protocol) -> a cairo surface
SurfacePtr pixmapSurface(int w, int h, const uint8_t *data, size_t n) {
    if (w <= 0 || h <= 0 || w > 1024 || h > 1024 || n < size_t(w) * h * 4)
        return nullptr;
    SurfacePtr s(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h));
    if (cairo_surface_status(s.get()) != CAIRO_STATUS_SUCCESS)
        return nullptr;
    cairo_surface_flush(s.get());
    unsigned char *dst = cairo_image_surface_get_data(s.get());
    int stride = cairo_image_surface_get_stride(s.get());
    for (int y = 0; y < h; ++y) {
        auto *row = reinterpret_cast<uint32_t *>(dst + y * stride);
        for (int x = 0; x < w; ++x) {
            const uint8_t *p = data + (size_t(y) * w + x) * 4;
            uint32_t a = p[0], r = p[1] * a / 255, g = p[2] * a / 255, b = p[3] * a / 255;
            row[x] = a << 24 | r << 16 | g << 8 | b;
        }
    }
    cairo_surface_mark_dirty(s.get());
    return s;
}

// a(iiay): the largest of the sizes offered
SurfacePtr readPixmaps(sd_bus_message *m) {
    SurfacePtr best;
    int best_w = 0;
    if (sd_bus_message_enter_container(m, 'a', "(iiay)") <= 0)
        return nullptr;
    while (sd_bus_message_enter_container(m, 'r', "iiay") > 0) {
        int32_t w = 0, h = 0;
        const void *data = nullptr;
        size_t n = 0;
        if (sd_bus_message_read(m, "ii", &w, &h) >= 0 && sd_bus_message_read_array(m, 'y', &data, &n) >= 0 &&
            w > best_w) {
            if (auto s = pixmapSurface(w, h, static_cast<const uint8_t *>(data), n)) {
                best = std::move(s);
                best_w = w;
            }
        }
        sd_bus_message_exit_container(m);
    }
    sd_bus_message_exit_container(m);
    return best;
}

// a variant holding a string or object path, else ""
bool readStringVariant(sd_bus_message *m, std::string &out) {
    char type = 0;
    const char *contents = nullptr;
    if (sd_bus_message_peek_type(m, &type, &contents) < 0 || type != 'v' || !contents)
        return false;
    if (strcmp(contents, "s") && strcmp(contents, "o")) {
        sd_bus_message_skip(m, "v");
        return false;
    }
    const char *s = nullptr;
    if (sd_bus_message_read(m, "v", contents, &s) < 0)
        return false;
    out = s ? s : "";
    return true;
}

// dbusmenu labels mark the access key with "_" ("__" is a "_")
std::string menuLabel(const std::string &l) {
    std::string out;
    for (size_t i = 0; i < l.size(); ++i) {
        if (l[i] == '_') {
            if (i + 1 < l.size() && l[i + 1] == '_') {
                out += '_';
                ++i;
            }
            continue;
        }
        out += l[i];
    }
    return out;
}

} // namespace

// sd-bus callbacks, with access to the Tray
struct TrayCallbacks {
    static int fd(int, uint32_t, void *d) {
        static_cast<Tray *>(d)->process();
        return 0;
    }
    static int timer(void *d) {
        static_cast<Tray *>(d)->process();
        return 0;
    }
    static int watcherMsg(sd_bus_message *m, void *d, sd_bus_error *) {
        return static_cast<Tray *>(d)->handleWatcher(m);
    }
    static int nameRequest(sd_bus_message *m, void *d, sd_bus_error *) {
        auto *t = static_cast<Tray *>(d);
        if (!sd_bus_message_is_method_error(m, nullptr)) {
            uint32_t r = 0;
            sd_bus_message_read(m, "u", &r);
            if (r == 1 || r == 4) { // primary owner, already owner
                t->m_watcher = true;
                wlr_log(WLR_INFO, "tray: StatusNotifierWatcher on the session bus");
                t->emitWatcher("StatusNotifierHostRegistered", nullptr);
                return 0;
            }
        }
        // another watcher runs (another tray, a desktop daemon): be a host
        wlr_log(WLR_INFO, "tray: using the StatusNotifierWatcher of another program");
        t->useExternalWatcher();
        return 0;
    }
    static int nameOwner(sd_bus_message *m, void *d, sd_bus_error *) {
        const char *name = nullptr, *old_owner = nullptr, *new_owner = nullptr;
        if (sd_bus_message_read(m, "sss", &name, &old_owner, &new_owner) < 0)
            return 0;
        if (name && new_owner && !*new_owner)
            static_cast<Tray *>(d)->removeItemsOf(name);
        return 0;
    }
    static int itemSignal(sd_bus_message *, void *d, sd_bus_error *) {
        auto *c = static_cast<Ctx *>(d);
        if (Tray::Item *it = c->tray->findItem(c->key))
            c->tray->refresh(*it);
        return 0;
    }
    static int getAll(sd_bus_message *m, void *d, sd_bus_error *) {
        auto *c = static_cast<Ctx *>(d);
        Tray::Item *it = c->tray->findItem(c->key);
        if (!it)
            return 0;
        if (it->getAll) {
            sd_bus_slot_unref(it->getAll); // our reference; the call is over
            it->getAll = nullptr;
        }
        if (sd_bus_message_is_method_error(m, nullptr)) {
            wlr_log(WLR_DEBUG, "tray: %s: %s", it->key.c_str(), sd_bus_message_get_error(m)->message);
        } else {
            c->tray->parseProperties(*it, m);
            it->ready = true;
            c->tray->changed();
        }
        if (it->dirty) {
            it->dirty = false;
            c->tray->refresh(*it);
        }
        return 0;
    }
    static int callReply(sd_bus_message *m, void *d, sd_bus_error *) {
        // Activate and ContextMenu: AppIndicator items have none (an error),
        // they want their menu shown
        auto *c = static_cast<Ctx *>(d);
        if (c->flag && sd_bus_message_is_method_error(m, nullptr))
            if (Tray::Item *it = c->tray->findItem(c->key))
                if (!it->menuPath.empty())
                    c->tray->openMenu(*it, c->x, c->y);
        return 0;
    }
    static int ignore(sd_bus_message *, void *, sd_bus_error *) { return 0; }
    static int layout(sd_bus_message *m, void *d, sd_bus_error *) {
        auto *c = static_cast<Ctx *>(d);
        if (sd_bus_message_is_method_error(m, nullptr)) {
            wlr_log(WLR_INFO, "tray: menu of %s: %s", c->key.c_str(), sd_bus_message_get_error(m)->message);
            return 0;
        }
        Tray::Item *it = c->tray->findItem(c->key);
        if (it)
            c->tray->showLayout(*it, m, c->x, c->y);
        return 0;
    }
    static int externalItems(sd_bus_message *m, void *d, sd_bus_error *) {
        auto *t = static_cast<Tray *>(d);
        if (sd_bus_message_is_method_error(m, nullptr))
            return 0;
        if (sd_bus_message_enter_container(m, 'v', "as") <= 0)
            return 0;
        char **items = nullptr;
        if (sd_bus_message_read_strv(m, &items) >= 0 && items) {
            for (char **p = items; *p; ++p) {
                t->addRegistered(*p, nullptr);
                free(*p);
            }
            free(items);
        }
        return 0;
    }
    static int externalSignal(sd_bus_message *m, void *d, sd_bus_error *) {
        auto *t = static_cast<Tray *>(d);
        const char *s = nullptr;
        if (sd_bus_message_read(m, "s", &s) < 0 || !s)
            return 0;
        if (strcmp(sd_bus_message_get_member(m), "StatusNotifierItemRegistered") == 0)
            t->addRegistered(s, nullptr);
        else
            t->removeRegistered(s);
        return 0;
    }
};

Tray::Tray(Server &s) : m_server(s) {
    if (const char *e = getenv("FBWL_TRAY"); e && strcmp(e, "0") == 0)
        return;
    if (!getenv("DBUS_SESSION_BUS_ADDRESS") && !getenv("XDG_RUNTIME_DIR"))
        return;
    int r = sd_bus_open_user(&m_bus);
    if (r < 0) {
        wlr_log(WLR_INFO, "tray: no D-Bus session bus (%s), no system tray", strerror(-r));
        m_bus = nullptr;
        return;
    }
    m_fdSource = wl_event_loop_add_fd(s.loop, sd_bus_get_fd(m_bus), WL_EVENT_READABLE, TrayCallbacks::fd, this);
    m_timer = wl_event_loop_add_timer(s.loop, TrayCallbacks::timer, this);
    sd_bus_match_signal_async(m_bus, &m_nameOwner, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                              "org.freedesktop.DBus", "NameOwnerChanged", TrayCallbacks::nameOwner, nullptr, this);
    sd_bus_add_object(m_bus, &m_watcherObject, kWatcherPath, TrayCallbacks::watcherMsg, this);
    sd_bus_request_name_async(m_bus, nullptr, kWatcherName, 0, TrayCallbacks::nameRequest, this);
    updateEvents();
}

Tray::~Tray() {
    m_items.clear(); // their slots first
    for (sd_bus_slot *&s : m_extWatcher)
        s = sd_bus_slot_unref(s);
    m_watcherObject = sd_bus_slot_unref(m_watcherObject);
    m_nameOwner = sd_bus_slot_unref(m_nameOwner);
    if (m_fdSource)
        wl_event_source_remove(m_fdSource);
    if (m_timer)
        wl_event_source_remove(m_timer);
    if (m_bus)
        sd_bus_flush_close_unref(m_bus); // frees the floating slots (and their Ctx)
}

Tray::Item::~Item() {
    if (getAll)
        sd_bus_slot_unref(getAll);
    for (sd_bus_slot *s : slots)
        sd_bus_slot_unref(s);
}

void Tray::process() {
    if (!m_bus)
        return;
    for (int i = 0; i < 1000; ++i) { // bounded: keep the compositor responsive
        int r = sd_bus_process(m_bus, nullptr);
        if (r <= 0) {
            if (r < 0 && r != -EAGAIN) {
                wlr_log(WLR_ERROR, "tray: D-Bus connection lost (%s)", strerror(-r));
                // keep the items (shown as they are) but stop listening
                wl_event_source_remove(m_fdSource);
                m_fdSource = nullptr;
                return;
            }
            break;
        }
    }
    updateEvents();
}

void Tray::updateEvents() {
    if (!m_bus || !m_fdSource)
        return;
    int ev = sd_bus_get_events(m_bus);
    uint32_t mask = 0;
    if (ev & POLLIN)
        mask |= WL_EVENT_READABLE;
    if (ev & POLLOUT)
        mask |= WL_EVENT_WRITABLE;
    wl_event_source_fd_update(m_fdSource, mask);
    uint64_t usec = 0;
    if (sd_bus_get_timeout(m_bus, &usec) >= 0 && usec != UINT64_MAX) {
        timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        uint64_t now_us = uint64_t(now.tv_sec) * 1000000 + now.tv_nsec / 1000;
        int ms = usec <= now_us ? 1 : static_cast<int>(std::min<uint64_t>((usec - now_us + 999) / 1000, 1 << 30));
        wl_event_source_timer_update(m_timer, ms);
    } else {
        wl_event_source_timer_update(m_timer, 0);
    }
}

void Tray::flush() {
    // what we queued goes out when the bus is writable; process() also
    // handles the replies that may already be there
    if (m_bus)
        wl_event_loop_add_idle(m_server.loop, [](void *d) { static_cast<Tray *>(d)->process(); }, this);
}

// --- items -----------------------------------------------------------------

Tray::Item *Tray::findItem(const std::string &key) {
    for (auto &it : m_items)
        if (it->key == key)
            return it.get();
    return nullptr;
}

void Tray::addItem(const std::string &service, const std::string &path) {
    std::string key = service + path;
    if (findItem(key) || service.empty() || path.empty() || path[0] != '/')
        return;
    auto it = std::make_unique<Item>();
    it->key = key;
    it->service = service;
    it->path = path;
    sd_bus_slot *slot = nullptr;
    auto *ctx = new Ctx{this, key};
    if (sd_bus_match_signal_async(m_bus, &slot, service.c_str(), path.c_str(), kItemIface, nullptr,
                                  TrayCallbacks::itemSignal, nullptr, ctx) >= 0) {
        sd_bus_slot_set_destroy_callback(slot, destroyCtx);
        it->slots.push_back(slot);
    } else {
        delete ctx;
    }
    Item &ref = *it;
    m_items.push_back(std::move(it));
    wlr_log(WLR_INFO, "tray: item %s", key.c_str());
    refresh(ref);
}

void Tray::removeItem(const std::string &key) {
    auto it = std::find_if(m_items.begin(), m_items.end(), [&](auto &i) { return i->key == key; });
    if (it == m_items.end())
        return;
    wlr_log(WLR_INFO, "tray: item %s gone", key.c_str());
    m_items.erase(it);
    if (m_watcher)
        emitWatcher("StatusNotifierItemUnregistered", &key);
    changed();
}

void Tray::removeItemsOf(const std::string &owner) {
    std::vector<std::string> gone;
    for (auto &it : m_items)
        if (it->service == owner)
            gone.push_back(it->key);
    for (const auto &k : gone)
        removeItem(k);
}

// "service", ":1.42/path" or "/path" (with `sender`) as registered
void Tray::addRegistered(const std::string &what, const char *sender) {
    if (what.empty())
        return;
    if (what[0] == '/') {
        if (sender)
            addItem(sender, what);
        return;
    }
    size_t slash = what.find('/');
    if (slash == std::string::npos)
        addItem(what, "/StatusNotifierItem");
    else
        addItem(what.substr(0, slash), what.substr(slash));
}

void Tray::removeRegistered(const std::string &what) {
    size_t slash = what.find('/');
    removeItem(slash == std::string::npos ? what + "/StatusNotifierItem" : what);
}

void Tray::refresh(Item &it) {
    if (it.getAll) {
        it.dirty = true;
        return;
    }
    callAsync(m_bus, &it.getAll, new Ctx{this, it.key}, it.service, it.path, "org.freedesktop.DBus.Properties",
              "GetAll", TrayCallbacks::getAll, "s", kItemIface);
    flush();
}

void Tray::parseProperties(Item &it, sd_bus_message *m) {
    if (sd_bus_message_enter_container(m, 'a', "{sv}") <= 0)
        return;
    while (sd_bus_message_enter_container(m, 'e', "sv") > 0) {
        const char *key = nullptr;
        if (sd_bus_message_read(m, "s", &key) < 0 || !key) {
            sd_bus_message_exit_container(m);
            break;
        }
        std::string k = key;
        if (k == "Id")
            readStringVariant(m, it.id);
        else if (k == "Title")
            readStringVariant(m, it.title);
        else if (k == "Status")
            readStringVariant(m, it.status);
        else if (k == "IconName")
            readStringVariant(m, it.iconName);
        else if (k == "AttentionIconName")
            readStringVariant(m, it.attentionIconName);
        else if (k == "IconThemePath")
            readStringVariant(m, it.iconThemePath);
        else if (k == "Menu")
            readStringVariant(m, it.menuPath);
        else if (k == "ItemIsMenu") {
            int b = 0;
            if (sd_bus_message_read(m, "v", "b", &b) >= 0)
                it.itemIsMenu = b;
        } else if (k == "IconPixmap" || k == "AttentionIconPixmap") {
            SurfacePtr p;
            if (sd_bus_message_enter_container(m, 'v', "a(iiay)") > 0) {
                p = readPixmaps(m);
                sd_bus_message_exit_container(m);
            } else {
                sd_bus_message_skip(m, "v");
            }
            (k == "IconPixmap" ? it.pixmap : it.attentionPixmap) = std::move(p);
        } else {
            sd_bus_message_skip(m, "v");
        }
        sd_bus_message_exit_container(m);
    }
    sd_bus_message_exit_container(m);
    it.icon.reset(); // drawn again
    it.iconFrom.clear();
}

std::vector<Tray::Item *> Tray::visibleItems() const {
    std::vector<Item *> out;
    for (const auto &it : m_items)
        if (it->ready && it->status != "Passive")
            out.push_back(it.get());
    return out;
}

void Tray::changed() {
    if (m_server.toolbar)
        m_server.toolbar->update();
}

std::string Tray::iconTheme() const {
    if (m_themeRead)
        return m_theme;
    m_themeRead = true;
    m_theme = m_server.config.str("session.iconTheme");
    if (m_theme.empty()) {
        // GNOME's setting (also what GTK uses on Wayland)
        if (GSettingsSchemaSource *src = g_settings_schema_source_get_default()) {
            if (GSettingsSchema *schema = g_settings_schema_source_lookup(src, "org.gnome.desktop.interface", TRUE)) {
                if (g_settings_schema_has_key(schema, "icon-theme")) {
                    GSettings *gs = g_settings_new_full(schema, nullptr, nullptr);
                    gchar *t = g_settings_get_string(gs, "icon-theme");
                    if (t)
                        m_theme = t;
                    g_free(t);
                    g_object_unref(gs);
                }
                g_settings_schema_unref(schema);
            }
        }
    }
    if (m_theme.empty()) {
        // GTK's settings.ini
        bool ok = false;
        std::string home = getenv("HOME") ? getenv("HOME") : "";
        std::string text = readFile(home + "/.config/gtk-3.0/settings.ini", &ok);
        for (const auto &line : split(text, '\n')) {
            size_t eq = line.find('=');
            if (eq != std::string::npos && trim(line.substr(0, eq)) == "gtk-icon-theme-name")
                m_theme = trim(line.substr(eq + 1));
        }
    }
    if (m_theme.empty())
        m_theme = "hicolor";
    return m_theme;
}

cairo_surface_t *Tray::iconFor(Item &it, int px, const double rgb[3]) {
    if (px <= 0)
        return nullptr;
    bool attention = it.status == "NeedsAttention";
    const std::string &name = attention && !it.attentionIconName.empty() ? it.attentionIconName : it.iconName;
    cairo_surface_t *pix = attention && it.attentionPixmap ? it.attentionPixmap.get() : it.pixmap.get();
    char color[32];
    snprintf(color, sizeof color, "%.3f,%.3f,%.3f", rgb[0], rgb[1], rgb[2]);
    std::string from = (!name.empty() ? "name:" + name : pix ? "pixmap" : "") + "@" + color;
    if (it.icon && it.iconSize == px && it.iconFrom == from)
        return it.icon.get();
    it.icon.reset();
    it.iconSize = px;
    it.iconFrom = from;
    if (!name.empty()) {
        std::vector<std::string> extra;
        if (!it.iconThemePath.empty())
            extra.push_back(it.iconThemePath);
        std::string path = findIconWithFallbacks(name, px, 1, iconTheme(), extra);
        if (!path.empty())
            it.icon.reset(loadImage(path, px, px));
        if (it.icon && isSymbolicIcon(path)) {
            // monochrome: in the text colour, its shape from the alpha
            cairo_surface_t *src = it.icon.get();
            int w = cairo_image_surface_get_width(src), h = cairo_image_surface_get_height(src);
            SurfacePtr s(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h));
            cairo_t *cr = cairo_create(s.get());
            cairo_set_source_rgb(cr, rgb[0], rgb[1], rgb[2]);
            cairo_mask_surface(cr, src, 0, 0);
            cairo_destroy(cr);
            it.icon = std::move(s);
        }
    }
    if (!it.icon && pix) {
        // scale the pixmap to px
        int w = cairo_image_surface_get_width(pix), h = cairo_image_surface_get_height(pix);
        SurfacePtr s(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, px, px));
        cairo_t *cr = cairo_create(s.get());
        double f = std::min(double(px) / w, double(px) / h);
        cairo_translate(cr, (px - w * f) / 2, (px - h * f) / 2);
        cairo_scale(cr, f, f);
        cairo_set_source_surface(cr, pix, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
        cairo_paint(cr);
        cairo_destroy(cr);
        it.icon = std::move(s);
    }
    return it.icon.get();
}

// --- input -----------------------------------------------------------------

void Tray::call(Item &it, const char *method, int x, int y, bool menu_on_error) {
    auto *ctx = new Ctx{this, it.key, x, y, menu_on_error};
    callAsync(m_bus, nullptr, ctx, it.service, it.path, kItemIface, method, TrayCallbacks::callReply, "ii", x, y);
    flush();
}

void Tray::click(Item &it, int button, int x, int y) {
    if (!m_bus)
        return;
    if (button == 1) {
        if (it.itemIsMenu && !it.menuPath.empty())
            openMenu(it, x, y);
        else
            call(it, "Activate", x, y, true);
    } else if (button == 2) {
        call(it, "SecondaryActivate", x, y, false);
    } else if (button == 3) {
        if (!it.menuPath.empty())
            openMenu(it, x, y);
        else
            call(it, "ContextMenu", x, y, false);
    }
}

void Tray::scroll(Item &it, int delta, bool horizontal) {
    if (!m_bus || delta == 0)
        return;
    callAsync(m_bus, nullptr, new Ctx{this, it.key}, it.service, it.path, kItemIface, "Scroll",
              TrayCallbacks::ignore, "is", delta, horizontal ? "horizontal" : "vertical");
    flush();
}

// --- menus (com.canonical.dbusmenu) ----------------------------------------

void Tray::openMenu(Item &it, int x, int y) {
    if (it.menuPath.empty())
        return;
    // AboutToShow lets the application update the menu first
    callAsync(m_bus, nullptr, new Ctx{this, it.key}, it.service, it.menuPath, kMenuIface, "AboutToShow",
              TrayCallbacks::ignore, "i", 0);
    const char *none[] = {nullptr};
    sd_bus_message *m = nullptr;
    if (sd_bus_message_new_method_call(m_bus, &m, it.service.c_str(), it.menuPath.c_str(), kMenuIface, "GetLayout") < 0)
        return;
    sd_bus_message_append(m, "ii", 0, -1);
    sd_bus_message_append_strv(m, const_cast<char **>(none));
    sd_bus_slot *s = nullptr;
    auto *ctx = new Ctx{this, it.key, x, y};
    if (sd_bus_call_async(m_bus, &s, m, TrayCallbacks::layout, ctx, 0) >= 0) {
        sd_bus_slot_set_destroy_callback(s, destroyCtx);
        sd_bus_slot_set_floating(s, 1); // the bus takes a reference
        sd_bus_slot_unref(s);
    } else {
        delete ctx;
    }
    sd_bus_message_unref(m);
    flush();
}

namespace {

struct MenuNode {
    int id = 0;
    std::string label, type, toggleType, childrenDisplay;
    bool enabled = true, visible = true;
    int toggleState = -1;
    std::vector<MenuNode> children;
};

// (ia{sv}av), the message positioned at the struct's contents
bool readNode(sd_bus_message *m, MenuNode &n, int depth) {
    if (depth > 16 || sd_bus_message_read(m, "i", &n.id) < 0)
        return false;
    if (sd_bus_message_enter_container(m, 'a', "{sv}") <= 0)
        return false;
    while (sd_bus_message_enter_container(m, 'e', "sv") > 0) {
        const char *key = nullptr;
        sd_bus_message_read(m, "s", &key);
        std::string k = key ? key : "";
        if (k == "label" || k == "type" || k == "toggle-type" || k == "children-display") {
            std::string v;
            readStringVariant(m, v);
            (k == "label" ? n.label : k == "type" ? n.type : k == "toggle-type" ? n.toggleType : n.childrenDisplay) = v;
        } else if (k == "enabled" || k == "visible") {
            int b = 1;
            if (sd_bus_message_read(m, "v", "b", &b) >= 0)
                (k == "enabled" ? n.enabled : n.visible) = b;
            else
                sd_bus_message_skip(m, "v");
        } else if (k == "toggle-state") {
            int32_t v = -1;
            if (sd_bus_message_read(m, "v", "i", &v) >= 0)
                n.toggleState = v;
            else
                sd_bus_message_skip(m, "v");
        } else {
            sd_bus_message_skip(m, "v");
        }
        sd_bus_message_exit_container(m);
    }
    sd_bus_message_exit_container(m);
    if (sd_bus_message_enter_container(m, 'a', "v") <= 0)
        return false;
    while (sd_bus_message_enter_container(m, 'v', "(ia{sv}av)") > 0) {
        if (sd_bus_message_enter_container(m, 'r', "ia{sv}av") > 0) {
            MenuNode c;
            if (readNode(m, c, depth + 1))
                n.children.push_back(std::move(c));
            sd_bus_message_exit_container(m);
        }
        sd_bus_message_exit_container(m);
    }
    sd_bus_message_exit_container(m);
    return true;
}

} // namespace

void Tray::showLayout(Item &it, sd_bus_message *m, int x, int y) {
    uint32_t revision = 0;
    MenuNode root;
    if (sd_bus_message_read(m, "u", &revision) < 0 || sd_bus_message_enter_container(m, 'r', "ia{sv}av") <= 0 ||
        !readNode(m, root, 0)) {
        wlr_log(WLR_INFO, "tray: could not read the menu of %s", it.key.c_str());
        return;
    }
    std::string service = it.service, path = it.menuPath;
    std::function<std::unique_ptr<Menu>(const MenuNode &, const std::string &)> build =
        [&](const MenuNode &node, const std::string &title) {
            auto menu = std::make_unique<Menu>(m_server, title);
            auto lastIsSeparator = [&] {
                return menu->items.empty() || menu->items.back()->kind == MenuItem::Kind::Separator;
            };
            for (const MenuNode &c : node.children) {
                if (!c.visible)
                    continue;
                if (c.type == "separator") {
                    // like GTK and Qt: none at the top, never two in a row
                    // (hidden entries between them)
                    if (!lastIsSeparator())
                        menu->addSeparator();
                    continue;
                }
                std::string label = menuLabel(c.label);
                if (!c.children.empty() || c.childrenDisplay == "submenu") {
                    menu->addSubmenu(label, build(c, label));
                    continue;
                }
                int id = c.id;
                auto &mi = menu->addAction(label, [service, path, id](Server &s, CmdContext &) {
                    if (s.tray)
                        s.tray->menuEvent(service, path, id);
                });
                mi.enabled = c.enabled;
                if (!c.toggleType.empty()) {
                    bool on = c.toggleState == 1;
                    mi.selected = [on] { return on; };
                }
            }
            while (!menu->items.empty() && menu->items.back()->kind == MenuItem::Kind::Separator)
                menu->items.pop_back(); // none at the end
            if (menu->items.empty())
                menu->addNop("(empty)");
            return menu;
        };
    std::string title = !it.title.empty() ? it.title : it.id;
    auto menu = build(root, title);
    m_server.showTrayMenu(std::move(menu), x, y);
}

void Tray::menuEvent(const std::string &service, const std::string &path, int id) {
    if (!m_bus)
        return;
    sd_bus_message *m = nullptr;
    if (sd_bus_message_new_method_call(m_bus, &m, service.c_str(), path.c_str(), kMenuIface, "Event") < 0)
        return;
    sd_bus_message_append(m, "isvu", id, "clicked", "i", 0, static_cast<uint32_t>(time(nullptr)));
    sd_bus_call_async(m_bus, nullptr, m, TrayCallbacks::ignore, nullptr, 0);
    sd_bus_message_unref(m);
    flush();
}

// --- the watcher (org.kde.StatusNotifierWatcher) ---------------------------

int Tray::handleWatcher(sd_bus_message *m) {
    if (!m_watcher)
        return 0;
    const char *sender = sd_bus_message_get_sender(m);
    if (sd_bus_message_is_method_call(m, kWatcherName, "RegisterStatusNotifierItem")) {
        const char *arg = nullptr;
        if (sd_bus_message_read(m, "s", &arg) < 0 || !arg)
            return sd_bus_reply_method_errorf(m, SD_BUS_ERROR_INVALID_ARGS, "a service name or path");
        std::string a = arg, key;
        if (a.empty() || a[0] == '/')
            key = std::string(sender ? sender : "") + (a.empty() ? "/StatusNotifierItem" : a);
        else
            key = a.find('/') == std::string::npos ? a + "/StatusNotifierItem" : a;
        addRegistered(key, sender);
        sd_bus_reply_method_return(m, "");
        emitWatcher("StatusNotifierItemRegistered", &key);
        flush();
        return 1;
    }
    if (sd_bus_message_is_method_call(m, kWatcherName, "RegisterStatusNotifierHost")) {
        sd_bus_reply_method_return(m, "");
        emitWatcher("StatusNotifierHostRegistered", nullptr);
        flush();
        return 1;
    }
    auto appendProp = [&](sd_bus_message *r, const std::string &name) -> bool {
        if (name == "RegisteredStatusNotifierItems") {
            std::vector<std::string> keys;
            for (auto &it : m_items)
                keys.push_back(it->key);
            std::vector<char *> strv;
            for (auto &k : keys)
                strv.push_back(const_cast<char *>(k.c_str()));
            strv.push_back(nullptr);
            sd_bus_message_open_container(r, 'v', "as");
            sd_bus_message_append_strv(r, strv.data());
            sd_bus_message_close_container(r);
            return true;
        }
        if (name == "IsStatusNotifierHostRegistered")
            return sd_bus_message_append(r, "v", "b", 1) >= 0;
        if (name == "ProtocolVersion")
            return sd_bus_message_append(r, "v", "i", 0) >= 0;
        return false;
    };
    if (sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Properties", "Get")) {
        const char *iface = nullptr, *name = nullptr;
        sd_bus_message_read(m, "ss", &iface, &name);
        sd_bus_message *r = nullptr;
        sd_bus_message_new_method_return(m, &r);
        if (!name || !appendProp(r, name)) {
            sd_bus_message_unref(r);
            return sd_bus_reply_method_errorf(m, SD_BUS_ERROR_UNKNOWN_PROPERTY, "no property %s", name ? name : "");
        }
        sd_bus_send(m_bus, r, nullptr);
        sd_bus_message_unref(r);
        flush();
        return 1;
    }
    if (sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Properties", "GetAll")) {
        sd_bus_message *r = nullptr;
        sd_bus_message_new_method_return(m, &r);
        sd_bus_message_open_container(r, 'a', "{sv}");
        for (const char *p : {"RegisteredStatusNotifierItems", "IsStatusNotifierHostRegistered", "ProtocolVersion"}) {
            sd_bus_message_open_container(r, 'e', "sv");
            sd_bus_message_append(r, "s", p);
            appendProp(r, p);
            sd_bus_message_close_container(r);
        }
        sd_bus_message_close_container(r);
        sd_bus_send(m_bus, r, nullptr);
        sd_bus_message_unref(r);
        flush();
        return 1;
    }
    if (sd_bus_message_is_method_call(m, "org.freedesktop.DBus.Introspectable", "Introspect")) {
        sd_bus_reply_method_return(m, "s", kWatcherXml);
        flush();
        return 1;
    }
    return 0;
}

void Tray::emitWatcher(const char *signal, const std::string *arg) {
    if (!m_bus || !m_watcher)
        return;
    if (arg)
        sd_bus_emit_signal(m_bus, kWatcherPath, kWatcherName, signal, "s", arg->c_str());
    else
        sd_bus_emit_signal(m_bus, kWatcherPath, kWatcherName, signal, "");
    flush();
}

void Tray::useExternalWatcher() {
    std::string host = "org.kde.StatusNotifierHost-" + std::to_string(getpid());
    sd_bus_request_name_async(m_bus, nullptr, host.c_str(), 0, TrayCallbacks::ignore, nullptr);
    sd_bus_match_signal_async(m_bus, &m_extWatcher[0], kWatcherName, kWatcherPath, kWatcherName,
                              "StatusNotifierItemRegistered", TrayCallbacks::externalSignal, nullptr, this);
    sd_bus_match_signal_async(m_bus, &m_extWatcher[1], kWatcherName, kWatcherPath, kWatcherName,
                              "StatusNotifierItemUnregistered", TrayCallbacks::externalSignal, nullptr, this);
    sd_bus_call_method_async(m_bus, nullptr, kWatcherName, kWatcherPath, kWatcherName, "RegisterStatusNotifierHost",
                             TrayCallbacks::ignore, nullptr, "s", host.c_str());
    sd_bus_call_method_async(m_bus, nullptr, kWatcherName, kWatcherPath, "org.freedesktop.DBus.Properties", "Get",
                             TrayCallbacks::externalItems, this, "ss", kWatcherName, "RegisteredStatusNotifierItems");
    flush();
}

std::string Tray::describe() const {
    std::ostringstream o;
    for (const auto &it : m_items)
        o << it->key << "\tid=" << it->id << "\tstatus=" << it->status << "\ticon="
          << (!it->iconName.empty() ? it->iconName : it->pixmap ? "(pixmap)" : "") << "\tmenu=" << it->menuPath
          << "\tready=" << it->ready << "\n";
    return o.str();
}

} // namespace fbwl
