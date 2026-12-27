// fluxbox-wayland-xembed.cc - the X11 system tray (XEmbed, freedesktop
// System Tray Protocol: _NET_SYSTEM_TRAY_S0) for X11 programs that have no
// StatusNotifierItem (Wine programs, old Java/Swing and Tk, GTK2 builds),
// like KDE's xembedsniproxy: each icon window is embedded into a small
// container window (WM_CLASS fbwl-xembed, which fluxbox-wayland does not
// show), its picture is read from the X server (XWayland keeps every
// window's picture) and offered as a StatusNotifierItem, the tray the
// toolbar shows. Clicks and the wheel on it go to the icon window as
// button events. fluxbox-wayland starts it when XWayland is ready.
//
//   fluxbox-wayland-xembed      (DISPLAY and the session bus from the environment)
//
// Exits when the tray is another program's already, when the X server or
// the bus goes away, or on SIGTERM / SIGINT (the icons are given back to
// the root window, so another tray can take them).
// Part of fluxbox-wayland. MIT license, see COPYING.
#include <xcb/damage.h>
#include <xcb/xcb.h>
#include <xcb/xcb_icccm.h>
#include <systemd/sd-bus.h>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <poll.h>
#include <strings.h>
#include <time.h>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

constexpr int kSize = 32; // the icons' size (the tray scales them)
volatile sig_atomic_t g_quit = 0;
void onSignal(int) { g_quit = 1; }

xcb_connection_t *X = nullptr;
xcb_screen_t *screen = nullptr;
xcb_window_t manager = 0;
xcb_visualid_t argbVisual = 0;
xcb_colormap_t argbColormap = 0;
uint8_t damageEvent = 0;

xcb_atom_t atom(const char *name) {
    xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(X, xcb_intern_atom(X, 0, strlen(name), name), nullptr);
    xcb_atom_t a = r ? r->atom : static_cast<xcb_atom_t>(XCB_ATOM_NONE);
    free(r);
    return a;
}

xcb_atom_t A_TRAY, A_OPCODE, A_MANAGER, A_XEMBED, A_XEMBED_INFO, A_ORIENTATION, A_VISUAL, A_NET_WM_NAME, A_UTF8;

struct Icon {
    int id = 0;
    xcb_window_t window = 0, container = 0;
    xcb_damage_damage_t damage = 0;
    std::string path, title, appId;
    std::vector<uint8_t> argb; // kSize x kSize, network byte order A R G B
    // a bus connection of its own: when it closes the tray drops the item
    // (one connection for all would never close while the others are there)
    sd_bus *bus = nullptr;
    sd_bus_slot *slot = nullptr;
};
std::map<xcb_window_t, std::unique_ptr<Icon>> icons; // by icon window
int nextId = 1;

std::string windowString(xcb_window_t w, xcb_atom_t prop, xcb_atom_t type) {
    xcb_get_property_reply_t *r =
        xcb_get_property_reply(X, xcb_get_property(X, 0, w, prop, type, 0, 1024), nullptr);
    std::string s;
    if (r && xcb_get_property_value_length(r) > 0)
        s.assign(static_cast<const char *>(xcb_get_property_value(r)), xcb_get_property_value_length(r));
    free(r);
    return s;
}

// the icon's picture: the window's pixels from the X server (alpha when it
// has 32 bits, else opaque)
void grab(Icon &ic) {
    xcb_get_geometry_reply_t *g = xcb_get_geometry_reply(X, xcb_get_geometry(X, ic.window), nullptr);
    if (!g)
        return;
    int depth = g->depth, w = std::min<int>(g->width, kSize), h = std::min<int>(g->height, kSize);
    free(g);
    xcb_get_image_reply_t *img = xcb_get_image_reply(
        X, xcb_get_image(X, XCB_IMAGE_FORMAT_Z_PIXMAP, ic.window, 0, 0, w, h, ~0u), nullptr);
    ic.argb.assign(kSize * kSize * 4, 0);
    if (!img)
        return;
    const uint8_t *d = xcb_get_image_data(img);
    int len = xcb_get_image_data_length(img);
    if (len >= w * h * 4) {
        int stride = len / h;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const uint8_t *p = d + y * stride + x * 4; // B G R A (little endian 32 bpp)
                uint8_t *o = ic.argb.data() + (y * kSize + x) * 4;
                o[0] = depth == 32 ? p[3] : 0xff;
                o[1] = p[2];
                o[2] = p[1];
                o[3] = p[0];
            }
    }
    free(img);
}

// --- the StatusNotifierItem of an icon --------------------------------------

int propString(sd_bus *, const char *, const char *, const char *prop, sd_bus_message *reply, void *ud,
               sd_bus_error *) {
    auto *ic = static_cast<Icon *>(ud);
    if (!strcmp(prop, "Category"))
        return sd_bus_message_append(reply, "s", "ApplicationStatus");
    if (!strcmp(prop, "Id"))
        return sd_bus_message_append(reply, "s", ic->appId.c_str());
    if (!strcmp(prop, "Title"))
        return sd_bus_message_append(reply, "s", ic->title.c_str());
    if (!strcmp(prop, "Status"))
        return sd_bus_message_append(reply, "s", "Active");
    return sd_bus_message_append(reply, "s", "");
}

int propPixmap(sd_bus *, const char *, const char *, const char *, sd_bus_message *reply, void *ud, sd_bus_error *) {
    auto *ic = static_cast<Icon *>(ud);
    int r = sd_bus_message_open_container(reply, 'a', "(iiay)");
    if (r < 0)
        return r;
    if (!ic->argb.empty()) {
        sd_bus_message_open_container(reply, 'r', "iiay");
        sd_bus_message_append(reply, "ii", kSize, kSize);
        sd_bus_message_append_array(reply, 'y', ic->argb.data(), ic->argb.size());
        sd_bus_message_close_container(reply);
    }
    return sd_bus_message_close_container(reply);
}

int propFalse(sd_bus *, const char *, const char *, const char *, sd_bus_message *reply, void *, sd_bus_error *) {
    return sd_bus_message_append(reply, "b", 0);
}

// a button on the icon window, pressed and released (the icon's own menu
// or window opens like on an X11 tray)
void sendButton(Icon &ic, int button) {
    for (int press = 1; press >= 0; --press) {
        xcb_button_press_event_t ev{};
        ev.response_type = press ? XCB_BUTTON_PRESS : XCB_BUTTON_RELEASE;
        ev.detail = static_cast<xcb_button_t>(button);
        ev.time = XCB_CURRENT_TIME;
        ev.root = screen->root;
        ev.event = ic.window;
        ev.child = XCB_NONE;
        xcb_query_pointer_reply_t *qp = xcb_query_pointer_reply(X, xcb_query_pointer(X, screen->root), nullptr);
        ev.root_x = qp ? qp->root_x : 0;
        ev.root_y = qp ? qp->root_y : 0;
        free(qp);
        ev.event_x = kSize / 2;
        ev.event_y = kSize / 2;
        ev.state = press ? 0 : static_cast<uint16_t>(XCB_BUTTON_MASK_1 << (button - 1));
        ev.same_screen = 1;
        // no event mask: to the program that made the window, whatever it
        // selected (pystray's X11 backend selects no button events: sent
        // with ButtonPress as mask, the click went to nobody)
        xcb_send_event(X, 0, ic.window, XCB_EVENT_MASK_NO_EVENT, reinterpret_cast<const char *>(&ev));
    }
    xcb_flush(X);
}

int methodClick(sd_bus_message *m, void *ud, sd_bus_error *) {
    auto *ic = static_cast<Icon *>(ud);
    const char *member = sd_bus_message_get_member(m);
    int button = !strcmp(member, "Activate") ? 1 : !strcmp(member, "SecondaryActivate") ? 2 : 3;
    sendButton(*ic, button);
    return sd_bus_reply_method_return(m, "");
}

int methodScroll(sd_bus_message *m, void *ud, sd_bus_error *) {
    auto *ic = static_cast<Icon *>(ud);
    int delta = 0;
    const char *orientation = "vertical";
    sd_bus_message_read(m, "is", &delta, &orientation);
    bool horizontal = orientation && !strcasecmp(orientation, "horizontal");
    int n = std::max(1, std::abs(delta) / 120);
    // positive: up (or left) as the tray sends it
    int button = horizontal ? (delta > 0 ? 6 : 7) : (delta > 0 ? 4 : 5);
    for (int i = 0; i < n && delta != 0; ++i)
        sendButton(*ic, button);
    return sd_bus_reply_method_return(m, "");
}

const sd_bus_vtable kItemVtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("Category", "s", propString, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("Id", "s", propString, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("Title", "s", propString, 0, 0),
    SD_BUS_PROPERTY("Status", "s", propString, 0, 0),
    SD_BUS_PROPERTY("IconPixmap", "a(iiay)", propPixmap, 0, 0),
    SD_BUS_PROPERTY("ItemIsMenu", "b", propFalse, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_METHOD("Activate", "ii", "", methodClick, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("SecondaryActivate", "ii", "", methodClick, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("ContextMenu", "ii", "", methodClick, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("Scroll", "is", "", methodScroll, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_SIGNAL("NewIcon", "", 0),
    SD_BUS_SIGNAL("NewTitle", "", 0),
    SD_BUS_VTABLE_END,
};

void registerItem(Icon &ic) {
    if (sd_bus_open_user(&ic.bus) < 0 ||
        sd_bus_add_object_vtable(ic.bus, &ic.slot, ic.path.c_str(), "org.kde.StatusNotifierItem", kItemVtable, &ic) < 0) {
        fprintf(stderr, "fluxbox-wayland-xembed: cannot offer the icon of %s\n", ic.appId.c_str());
        return;
    }
    sd_bus_call_method_async(ic.bus, nullptr, "org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher",
                             "org.kde.StatusNotifierWatcher", "RegisterStatusNotifierItem", nullptr, nullptr, "s",
                             ic.path.c_str());
    sd_bus_flush(ic.bus);
}

// --- docking -------------------------------------------------------------------

void dock(xcb_window_t w) {
    if (icons.count(w))
        return;
    auto ic = std::make_unique<Icon>();
    ic->id = nextId++;
    ic->window = w;
    ic->path = "/StatusNotifierItem";
    // who it is: WM_CLASS (its class), its title
    std::string cls = windowString(w, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING);
    size_t nul = cls.find('\0');
    std::string instance = nul == std::string::npos ? cls : cls.substr(0, nul);
    std::string klass = nul == std::string::npos ? "" : cls.substr(nul + 1);
    if (!klass.empty() && klass.back() == '\0')
        klass.pop_back();
    ic->appId = !instance.empty() ? instance : !klass.empty() ? klass : "xembed-" + std::to_string(ic->id);
    ic->title = windowString(w, A_NET_WM_NAME, A_UTF8);
    if (ic->title.empty())
        ic->title = windowString(w, XCB_ATOM_WM_NAME, XCB_ATOM_STRING);
    if (ic->title.empty())
        ic->title = !klass.empty() ? klass : ic->appId;

    // the container: override redirect (no window manager), 32 bit so the
    // icon can be transparent, named so fluxbox-wayland does not show it
    ic->container = xcb_generate_id(X);
    uint32_t mask = XCB_CW_BACK_PIXEL | XCB_CW_BORDER_PIXEL | XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK |
                    XCB_CW_COLORMAP;
    uint32_t values[] = {0, 0, 1, XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY, argbColormap};
    xcb_create_window(X, 32, ic->container, screen->root, 0, 0, kSize, kSize, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT,
                      argbVisual, mask, values);
    const char wmclass[] = "fbwl-xembed\0fbwl-xembed";
    xcb_change_property(X, XCB_PROP_MODE_REPLACE, ic->container, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 8,
                        sizeof wmclass, wmclass);
    // the icon into it, at its size; told it is embedded (XEmbed)
    uint32_t ev = XCB_EVENT_MASK_STRUCTURE_NOTIFY | XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_change_window_attributes(X, w, XCB_CW_EVENT_MASK, &ev);
    xcb_reparent_window(X, w, ic->container, 0, 0);
    uint32_t size[] = {kSize, kSize};
    xcb_configure_window(X, w, XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, size);
    xcb_client_message_event_t cm{};
    cm.response_type = XCB_CLIENT_MESSAGE;
    cm.format = 32;
    cm.window = w;
    cm.type = A_XEMBED;
    cm.data.data32[0] = XCB_CURRENT_TIME;
    cm.data.data32[1] = 0; // XEMBED_EMBEDDED_NOTIFY
    cm.data.data32[3] = ic->container;
    cm.data.data32[4] = 0; // version
    xcb_send_event(X, 0, w, XCB_EVENT_MASK_NO_EVENT, reinterpret_cast<const char *>(&cm));
    xcb_map_window(X, w);
    xcb_map_window(X, ic->container);
    // its changes
    ic->damage = xcb_generate_id(X);
    xcb_damage_create(X, ic->damage, w, XCB_DAMAGE_REPORT_LEVEL_NON_EMPTY);
    xcb_flush(X);
    usleep(20000); // a first picture after it drew
    grab(*ic);
    Icon &ref = *ic;
    icons[w] = std::move(ic);
    registerItem(ref);
    fprintf(stderr, "fluxbox-wayland-xembed: docked %s (0x%x)\n", ref.appId.c_str(), w);
}

void undock(xcb_window_t w, bool destroyed) {
    auto it = icons.find(w);
    if (it == icons.end())
        return;
    Icon &ic = *it->second;
    if (!destroyed) {
        xcb_damage_destroy(X, ic.damage);
        xcb_reparent_window(X, w, screen->root, 0, 0);
    }
    xcb_destroy_window(X, ic.container);
    xcb_flush(X);
    // its connection closed: the tray drops its item
    sd_bus_slot_unref(ic.slot);
    if (ic.bus)
        sd_bus_flush_close_unref(ic.bus);
    fprintf(stderr, "fluxbox-wayland-xembed: %s gone\n", ic.appId.c_str());
    icons.erase(it);
}

void handle(xcb_generic_event_t *e) {
    uint8_t type = e->response_type & 0x7f;
    if (type == XCB_CLIENT_MESSAGE) {
        auto *cm = reinterpret_cast<xcb_client_message_event_t *>(e);
        if (cm->type == A_OPCODE && cm->data.data32[1] == 0) // SYSTEM_TRAY_REQUEST_DOCK
            dock(cm->data.data32[2]);
    } else if (type == XCB_DESTROY_NOTIFY) {
        undock(reinterpret_cast<xcb_destroy_notify_event_t *>(e)->window, true);
    } else if (type == XCB_REPARENT_NOTIFY) {
        auto *rn = reinterpret_cast<xcb_reparent_notify_event_t *>(e);
        auto it = icons.find(rn->window);
        if (it != icons.end() && rn->parent != it->second->container)
            undock(rn->window, false); // taken out by the program
    } else if (type == XCB_SELECTION_CLEAR) {
        fprintf(stderr, "fluxbox-wayland-xembed: another program took the tray\n");
        g_quit = 1;
    } else if (damageEvent && type == damageEvent + XCB_DAMAGE_NOTIFY) {
        auto *dn = reinterpret_cast<xcb_damage_notify_event_t *>(e);
        auto it = icons.find(dn->drawable);
        if (it != icons.end()) {
            xcb_damage_subtract(X, it->second->damage, XCB_NONE, XCB_NONE);
            grab(*it->second);
            if (it->second->bus) {
                sd_bus_emit_signal(it->second->bus, it->second->path.c_str(), "org.kde.StatusNotifierItem", "NewIcon", "");
                sd_bus_flush(it->second->bus);
            }
        }
    } else if (type == XCB_PROPERTY_NOTIFY) {
        auto *pn = reinterpret_cast<xcb_property_notify_event_t *>(e);
        auto it = icons.find(pn->window);
        if (it != icons.end() && (pn->atom == A_NET_WM_NAME || pn->atom == XCB_ATOM_WM_NAME)) {
            std::string t = windowString(pn->window, A_NET_WM_NAME, A_UTF8);
            if (t.empty())
                t = windowString(pn->window, XCB_ATOM_WM_NAME, XCB_ATOM_STRING);
            if (!t.empty() && t != it->second->title) {
                it->second->title = t;
                if (it->second->bus) {
                    sd_bus_emit_signal(it->second->bus, it->second->path.c_str(), "org.kde.StatusNotifierItem",
                                       "NewTitle", "");
                    sd_bus_flush(it->second->bus);
                }
            }
        }
    }
}

bool findArgbVisual() {
    for (xcb_depth_iterator_t d = xcb_screen_allowed_depths_iterator(screen); d.rem; xcb_depth_next(&d)) {
        if (d.data->depth != 32)
            continue;
        for (xcb_visualtype_iterator_t v = xcb_depth_visuals_iterator(d.data); v.rem; xcb_visualtype_next(&v))
            if (v.data->_class == XCB_VISUAL_CLASS_TRUE_COLOR) {
                argbVisual = v.data->visual_id;
                argbColormap = xcb_generate_id(X);
                xcb_create_colormap(X, XCB_COLORMAP_ALLOC_NONE, argbColormap, screen->root, argbVisual);
                return true;
            }
    }
    return false;
}

} // namespace

int main() {
    signal(SIGTERM, onSignal);
    signal(SIGINT, onSignal);
    signal(SIGPIPE, SIG_IGN);
    int screenNum = 0;
    X = xcb_connect(nullptr, &screenNum);
    if (xcb_connection_has_error(X)) {
        fprintf(stderr, "fluxbox-wayland-xembed: no X server (DISPLAY)\n");
        return 1;
    }
    xcb_screen_iterator_t si = xcb_setup_roots_iterator(xcb_get_setup(X));
    for (int i = 0; i < screenNum && si.rem; ++i)
        xcb_screen_next(&si);
    screen = si.data;
    std::string trayName = "_NET_SYSTEM_TRAY_S" + std::to_string(screenNum);
    A_TRAY = atom(trayName.c_str());
    A_OPCODE = atom("_NET_SYSTEM_TRAY_OPCODE");
    A_MANAGER = atom("MANAGER");
    A_XEMBED = atom("_XEMBED");
    A_XEMBED_INFO = atom("_XEMBED_INFO");
    A_ORIENTATION = atom("_NET_SYSTEM_TRAY_ORIENTATION");
    A_VISUAL = atom("_NET_SYSTEM_TRAY_VISUAL");
    A_NET_WM_NAME = atom("_NET_WM_NAME");
    A_UTF8 = atom("UTF8_STRING");

    // the tray is another program's (xembedsniproxy, stalonetray): leave it
    xcb_get_selection_owner_reply_t *own =
        xcb_get_selection_owner_reply(X, xcb_get_selection_owner(X, A_TRAY), nullptr);
    bool taken = own && own->owner != XCB_NONE;
    free(own);
    if (taken) {
        fprintf(stderr, "fluxbox-wayland-xembed: the X11 tray is another program's already\n");
        return 0;
    }
    if (!findArgbVisual()) {
        fprintf(stderr, "fluxbox-wayland-xembed: no 32 bit visual\n");
        return 1;
    }
    const xcb_query_extension_reply_t *dext = xcb_get_extension_data(X, &xcb_damage_id);
    if (!dext || !dext->present) {
        fprintf(stderr, "fluxbox-wayland-xembed: no DAMAGE extension\n");
        return 1;
    }
    damageEvent = dext->first_event;
    xcb_damage_query_version_reply_t *dv =
        xcb_damage_query_version_reply(X, xcb_damage_query_version(X, 1, 1), nullptr);
    free(dv);

    sd_bus *probe = nullptr;
    if (sd_bus_open_user(&probe) < 0) {
        fprintf(stderr, "fluxbox-wayland-xembed: no session bus\n");
        return 1;
    }
    sd_bus_flush_close_unref(probe);

    // the tray's window: owns the selection, tells the programs (MANAGER)
    manager = xcb_generate_id(X);
    uint32_t mev = XCB_EVENT_MASK_STRUCTURE_NOTIFY;
    xcb_create_window(X, XCB_COPY_FROM_PARENT, manager, screen->root, -1, -1, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY,
                      XCB_COPY_FROM_PARENT, XCB_CW_EVENT_MASK, &mev);
    uint32_t orientation = 0; // horizontal
    xcb_change_property(X, XCB_PROP_MODE_REPLACE, manager, A_ORIENTATION, XCB_ATOM_CARDINAL, 32, 1, &orientation);
    xcb_change_property(X, XCB_PROP_MODE_REPLACE, manager, A_VISUAL, XCB_ATOM_VISUALID, 32, 1, &argbVisual);
    xcb_set_selection_owner(X, manager, A_TRAY, XCB_CURRENT_TIME);
    own = xcb_get_selection_owner_reply(X, xcb_get_selection_owner(X, A_TRAY), nullptr);
    bool mine = own && own->owner == manager;
    free(own);
    if (!mine) {
        fprintf(stderr, "fluxbox-wayland-xembed: could not take the X11 tray\n");
        return 1;
    }
    xcb_client_message_event_t cm{};
    cm.response_type = XCB_CLIENT_MESSAGE;
    cm.format = 32;
    cm.window = screen->root;
    cm.type = A_MANAGER;
    cm.data.data32[0] = XCB_CURRENT_TIME;
    cm.data.data32[1] = A_TRAY;
    cm.data.data32[2] = manager;
    xcb_send_event(X, 0, screen->root, XCB_EVENT_MASK_STRUCTURE_NOTIFY, reinterpret_cast<const char *>(&cm));
    xcb_flush(X);
    fprintf(stderr, "fluxbox-wayland-xembed: the X11 tray (%s) is ours\n", trayName.c_str());

    while (!g_quit) {
        while (xcb_generic_event_t *e = xcb_poll_for_event(X)) {
            handle(e);
            free(e);
        }
        if (xcb_connection_has_error(X))
            break;
        std::vector<struct pollfd> fds = {{xcb_get_file_descriptor(X), POLLIN, 0}};
        std::vector<Icon *> owners;
        int timeout = 1000;
        for (auto &[w, ic] : icons) {
            if (!ic->bus)
                continue;
            while (sd_bus_process(ic->bus, nullptr) > 0) {
            }
            fds.push_back({sd_bus_get_fd(ic->bus), static_cast<short>(sd_bus_get_events(ic->bus)), 0});
            owners.push_back(ic.get());
            uint64_t usec = UINT64_MAX;
            if (sd_bus_get_timeout(ic->bus, &usec) >= 0 && usec != UINT64_MAX) {
                struct timespec ts;
                clock_gettime(CLOCK_MONOTONIC, &ts);
                uint64_t now = static_cast<uint64_t>(ts.tv_sec) * 1000000 + ts.tv_nsec / 1000;
                timeout = std::min(timeout, usec > now ? static_cast<int>((usec - now) / 1000 + 1) : 0);
            }
        }
        if (poll(fds.data(), fds.size(), timeout) < 0 && errno != EINTR)
            break;
        // an icon whose bus went away: its item is gone, the icon stays docked
        for (size_t k = 1; k < fds.size(); ++k)
            if (fds[k].revents & (POLLHUP | POLLERR)) {
                fprintf(stderr, "fluxbox-wayland-xembed: the bus went away\n");
                g_quit = 1;
            }
    }
    // the icons back to the root window: another tray takes them
    std::vector<xcb_window_t> ws;
    for (auto &[w, ic] : icons)
        ws.push_back(w);
    for (xcb_window_t w : ws)
        undock(w, false);
    xcb_destroy_window(X, manager);
    xcb_flush(X);
    xcb_disconnect(X);
    return 0;
}
