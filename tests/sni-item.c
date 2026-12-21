// sni-item.c - a StatusNotifierItem with a dbusmenu for tests/tray.sh.
// It prints the calls it gets, one per line:
//   Activate X Y | SecondaryActivate X Y | ContextMenu X Y | Scroll D ORIENTATION
//   AboutToShow ID | Event ID TYPE
//
//   sni-item SECONDS [--no-activate] [--activate-error NAME] [--status STATUS] [--icon NAME] [--id ID]
//
// --no-activate: no Activate method (like AppIndicator items, which only
// have a menu). --activate-error: Activate answers with that D-Bus error
// (e.g. org.freedesktop.DBus.Error.NoReply, what the caller gets from an
// application too busy to answer in time). Without --icon the icon is a
// 16x16 pixmap.
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <systemd/sd-bus.h>
#include <time.h>
#include <unistd.h>

static const char *status = "Active";
static const char *icon_name = "";
static const char *item_id = "fbwltest"; // --id: the Id property (systray.pinLeft/pinRight)
static const char *activate_error = NULL;

static int prop_str(sd_bus *bus, const char *path, const char *iface, const char *prop, sd_bus_message *reply,
                    void *userdata, sd_bus_error *err) {
    const char *v = "";
    if (!strcmp(prop, "Category"))
        v = "ApplicationStatus";
    else if (!strcmp(prop, "Id"))
        v = item_id;
    else if (!strcmp(prop, "Title"))
        v = "FBWL Test";
    else if (!strcmp(prop, "Status"))
        v = status;
    else if (!strcmp(prop, "IconName"))
        v = icon_name;
    return sd_bus_message_append(reply, "s", v);
}

static int prop_menu(sd_bus *bus, const char *path, const char *iface, const char *prop, sd_bus_message *reply,
                     void *userdata, sd_bus_error *err) {
    return sd_bus_message_append(reply, "o", "/MenuBar");
}

static int prop_false(sd_bus *bus, const char *path, const char *iface, const char *prop, sd_bus_message *reply,
                      void *userdata, sd_bus_error *err) {
    return sd_bus_message_append(reply, "b", 0);
}

static int prop_pixmap(sd_bus *bus, const char *path, const char *iface, const char *prop, sd_bus_message *reply,
                       void *userdata, sd_bus_error *err) {
    unsigned char px[16 * 16 * 4];
    for (int i = 0; i < 16 * 16; ++i) { // opaque red, ARGB network order
        px[i * 4 + 0] = 255;
        px[i * 4 + 1] = 255;
        px[i * 4 + 2] = 0;
        px[i * 4 + 3] = 0;
    }
    int r = sd_bus_message_open_container(reply, 'a', "(iiay)");
    r = r < 0 ? r : sd_bus_message_open_container(reply, 'r', "iiay");
    r = r < 0 ? r : sd_bus_message_append(reply, "ii", 16, 16);
    r = r < 0 ? r : sd_bus_message_append_array(reply, 'y', px, sizeof px);
    r = r < 0 ? r : sd_bus_message_close_container(reply);
    return r < 0 ? r : sd_bus_message_close_container(reply);
}

static int method_xy(sd_bus_message *m, void *userdata, sd_bus_error *err) {
    int x = 0, y = 0;
    sd_bus_message_read(m, "ii", &x, &y);
    printf("%s %d %d\n", sd_bus_message_get_member(m), x, y);
    fflush(stdout);
    if (activate_error && !strcmp(sd_bus_message_get_member(m), "Activate"))
        return sd_bus_reply_method_errorf(m, activate_error, "test error");
    return sd_bus_reply_method_return(m, "");
}

static int method_scroll(sd_bus_message *m, void *userdata, sd_bus_error *err) {
    int d = 0;
    const char *o = "";
    sd_bus_message_read(m, "is", &d, &o);
    printf("Scroll %d %s\n", d, o);
    fflush(stdout);
    return sd_bus_reply_method_return(m, "");
}

static const sd_bus_vtable item_vtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("Category", "s", prop_str, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("Id", "s", prop_str, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("Title", "s", prop_str, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("Status", "s", prop_str, 0, 0),
    SD_BUS_PROPERTY("IconName", "s", prop_str, 0, 0),
    SD_BUS_PROPERTY("IconPixmap", "a(iiay)", prop_pixmap, 0, 0),
    SD_BUS_PROPERTY("Menu", "o", prop_menu, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("ItemIsMenu", "b", prop_false, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_METHOD("Activate", "ii", "", method_xy, 0),
    SD_BUS_METHOD("SecondaryActivate", "ii", "", method_xy, 0),
    SD_BUS_METHOD("ContextMenu", "ii", "", method_xy, 0),
    SD_BUS_METHOD("Scroll", "is", "", method_scroll, 0),
    SD_BUS_SIGNAL("NewIcon", "", 0),
    SD_BUS_SIGNAL("NewStatus", "s", 0),
    SD_BUS_VTABLE_END,
};

// the same without Activate (an AppIndicator)
static const sd_bus_vtable item_vtable_noactivate[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("Category", "s", prop_str, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("Id", "s", prop_str, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("Title", "s", prop_str, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("Status", "s", prop_str, 0, 0),
    SD_BUS_PROPERTY("IconName", "s", prop_str, 0, 0),
    SD_BUS_PROPERTY("IconPixmap", "a(iiay)", prop_pixmap, 0, 0),
    SD_BUS_PROPERTY("Menu", "o", prop_menu, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("ItemIsMenu", "b", prop_false, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_METHOD("Scroll", "is", "", method_scroll, 0),
    SD_BUS_VTABLE_END,
};

// --- dbusmenu: ---, First, ---, Toggle (checked), More > Inner, ---, Hidden,
// ---, Disabled, --- (shown: First, ---, Toggle, More > Inner, ---, Disabled)

static int add_props(sd_bus_message *r, const char *label, const char *type, int toggle, int visible, int enabled,
                     int submenu) {
    int k = sd_bus_message_open_container(r, 'a', "{sv}");
    if (label && k >= 0)
        k = sd_bus_message_append(r, "{sv}", "label", "s", label);
    if (type && k >= 0)
        k = sd_bus_message_append(r, "{sv}", "type", "s", type);
    if (toggle >= 0 && k >= 0) {
        k = sd_bus_message_append(r, "{sv}", "toggle-type", "s", "checkmark");
        k = k < 0 ? k : sd_bus_message_append(r, "{sv}", "toggle-state", "i", toggle);
    }
    if (!visible && k >= 0)
        k = sd_bus_message_append(r, "{sv}", "visible", "b", 0);
    if (!enabled && k >= 0)
        k = sd_bus_message_append(r, "{sv}", "enabled", "b", 0);
    if (submenu && k >= 0)
        k = sd_bus_message_append(r, "{sv}", "children-display", "s", "submenu");
    return k < 0 ? k : sd_bus_message_close_container(r);
}

static int begin_child(sd_bus_message *r, int id) {
    int k = sd_bus_message_open_container(r, 'v', "(ia{sv}av)");
    k = k < 0 ? k : sd_bus_message_open_container(r, 'r', "ia{sv}av");
    return k < 0 ? k : sd_bus_message_append(r, "i", id);
}

static int end_child(sd_bus_message *r) {
    int k = sd_bus_message_close_container(r);
    return k < 0 ? k : sd_bus_message_close_container(r);
}

static int leaf(sd_bus_message *r, int id, const char *label, const char *type, int toggle, int visible,
                int enabled) {
    int k = begin_child(r, id);
    k = k < 0 ? k : add_props(r, label, type, toggle, visible, enabled, 0);
    k = k < 0 ? k : sd_bus_message_open_container(r, 'a', "v");
    k = k < 0 ? k : sd_bus_message_close_container(r);
    return k < 0 ? k : end_child(r);
}

static int method_layout(sd_bus_message *m, void *userdata, sd_bus_error *err) {
    sd_bus_message *r = NULL;
    int k = sd_bus_message_new_method_return(m, &r);
    k = k < 0 ? k : sd_bus_message_append(r, "u", 1);
    k = k < 0 ? k : sd_bus_message_open_container(r, 'r', "ia{sv}av");
    k = k < 0 ? k : sd_bus_message_append(r, "i", 0);
    k = k < 0 ? k : add_props(r, NULL, NULL, -1, 1, 1, 1);
    k = k < 0 ? k : sd_bus_message_open_container(r, 'a', "v");
    k = k < 0 ? k : leaf(r, 11, NULL, "separator", -1, 1, 1);
    k = k < 0 ? k : leaf(r, 1, "_First", NULL, -1, 1, 1);
    k = k < 0 ? k : leaf(r, 2, NULL, "separator", -1, 1, 1);
    k = k < 0 ? k : leaf(r, 3, "Toggle", NULL, 1, 1, 1);
    // More > Inner
    k = k < 0 ? k : begin_child(r, 4);
    k = k < 0 ? k : add_props(r, "More", NULL, -1, 1, 1, 1);
    k = k < 0 ? k : sd_bus_message_open_container(r, 'a', "v");
    k = k < 0 ? k : leaf(r, 5, "Inner", NULL, -1, 1, 1);
    k = k < 0 ? k : sd_bus_message_close_container(r);
    k = k < 0 ? k : end_child(r);
    k = k < 0 ? k : leaf(r, 8, NULL, "separator", -1, 1, 1);
    k = k < 0 ? k : leaf(r, 6, "Hidden", NULL, -1, 0, 1);
    k = k < 0 ? k : leaf(r, 9, NULL, "separator", -1, 1, 1);
    k = k < 0 ? k : leaf(r, 7, "Disabled", NULL, -1, 1, 0);
    k = k < 0 ? k : leaf(r, 10, NULL, "separator", -1, 1, 1);
    k = k < 0 ? k : sd_bus_message_close_container(r);
    k = k < 0 ? k : sd_bus_message_close_container(r);
    if (k >= 0)
        k = sd_bus_send(NULL, r, NULL);
    sd_bus_message_unref(r);
    return k;
}

static int method_event(sd_bus_message *m, void *userdata, sd_bus_error *err) {
    int id = 0;
    const char *type = "";
    sd_bus_message_read(m, "is", &id, &type);
    printf("Event %d %s\n", id, type);
    fflush(stdout);
    return sd_bus_reply_method_return(m, "");
}

static int method_about(sd_bus_message *m, void *userdata, sd_bus_error *err) {
    int id = 0;
    sd_bus_message_read(m, "i", &id);
    printf("AboutToShow %d\n", id);
    fflush(stdout);
    return sd_bus_reply_method_return(m, "b", 0);
}

static int prop_version(sd_bus *bus, const char *path, const char *iface, const char *prop, sd_bus_message *reply,
                        void *userdata, sd_bus_error *err) {
    return sd_bus_message_append(reply, "u", 3);
}

static const sd_bus_vtable menu_vtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("Version", "u", prop_version, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_METHOD("GetLayout", "iias", "u(ia{sv}av)", method_layout, 0),
    SD_BUS_METHOD("Event", "isvu", "", method_event, 0),
    SD_BUS_METHOD("AboutToShow", "i", "b", method_about, 0),
    SD_BUS_VTABLE_END,
};

int main(int argc, char **argv) {
    double seconds = argc > 1 ? atof(argv[1]) : 10;
    int no_activate = 0;
    for (int i = 2; i < argc; ++i) {
        if (!strcmp(argv[i], "--no-activate"))
            no_activate = 1;
        else if (!strcmp(argv[i], "--activate-error") && i + 1 < argc)
            activate_error = argv[++i];
        else if (!strcmp(argv[i], "--status") && i + 1 < argc)
            status = argv[++i];
        else if (!strcmp(argv[i], "--icon") && i + 1 < argc)
            icon_name = argv[++i];
        else if (!strcmp(argv[i], "--id") && i + 1 < argc)
            item_id = argv[++i];
    }
    sd_bus *bus = NULL;
    if (sd_bus_open_user(&bus) < 0) {
        fprintf(stderr, "no session bus\n");
        return 1;
    }
    char name[128];
    snprintf(name, sizeof name, "org.kde.StatusNotifierItem-%d-1", (int)getpid());
    sd_bus_add_object_vtable(bus, NULL, "/StatusNotifierItem", "org.kde.StatusNotifierItem",
                             no_activate ? item_vtable_noactivate : item_vtable, NULL);
    sd_bus_add_object_vtable(bus, NULL, "/MenuBar", "com.canonical.dbusmenu", menu_vtable, NULL);
    if (sd_bus_request_name(bus, name, 0) < 0) {
        fprintf(stderr, "cannot own %s\n", name);
        return 1;
    }
    sd_bus_error e = SD_BUS_ERROR_NULL;
    if (sd_bus_call_method(bus, "org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher",
                           "org.kde.StatusNotifierWatcher", "RegisterStatusNotifierItem", &e, NULL, "s", name) < 0) {
        fprintf(stderr, "no watcher: %s\n", e.message ? e.message : "");
        sd_bus_error_free(&e);
        return 1;
    }
    printf("registered %s\n", name);
    fflush(stdout);
    struct timespec t0, t;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (;;) {
        clock_gettime(CLOCK_MONOTONIC, &t);
        double el = (t.tv_sec - t0.tv_sec) + (t.tv_nsec - t0.tv_nsec) / 1e9;
        if (el > seconds)
            break;
        int r = sd_bus_process(bus, NULL);
        if (r < 0)
            break;
        if (r == 0)
            sd_bus_wait(bus, 100000);
    }
    sd_bus_flush_close_unref(bus);
    return 0;
}
