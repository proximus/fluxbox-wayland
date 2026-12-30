// x11-trayicon.c - an X11 tray icon (XEmbed, freedesktop System Tray
// Protocol) for tests/xembed.sh:
//
//   x11-trayicon SECONDS NAME          a red 32x32 icon docked into the tray;
//                                      prints "button N" for each button it gets,
//                                      SIGUSR1 makes it green
//   x11-trayicon SECONDS owner         owns the tray selection itself (another tray)
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <xcb/xcb.h>

static xcb_atom_t atom(xcb_connection_t *c, const char *name) {
    xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(c, xcb_intern_atom(c, 0, strlen(name), name), NULL);
    xcb_atom_t a = r ? r->atom : XCB_ATOM_NONE;
    free(r);
    return a;
}

static volatile sig_atomic_t green;
static void on_usr1(int sig) { (void)sig; green = 1; }

int main(int argc, char **argv) {
    double seconds = argc > 1 ? atof(argv[1]) : 10;
    const char *name = argc > 2 ? argv[2] : "x11-trayicon";
    signal(SIGUSR1, on_usr1);
    int screen_num = 0;
    xcb_connection_t *c = xcb_connect(NULL, &screen_num);
    if (xcb_connection_has_error(c))
        return 1;
    xcb_screen_t *scr = xcb_setup_roots_iterator(xcb_get_setup(c)).data;
    char sel_name[32];
    snprintf(sel_name, sizeof sel_name, "_NET_SYSTEM_TRAY_S%d", screen_num);
    xcb_atom_t tray = atom(c, sel_name);

    xcb_window_t win = xcb_generate_id(c);
    // no button events selected, like pystray's X11 backend: the tray's
    // clicks must come anyway (to the window's maker)
    uint32_t values[] = {0xff0000, XCB_EVENT_MASK_EXPOSURE};
    xcb_create_window(c, XCB_COPY_FROM_PARENT, win, scr->root, 0, 0, 32, 32, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT,
                      scr->root_visual, XCB_CW_BACK_PIXEL | XCB_CW_EVENT_MASK, values);

    if (!strcmp(name, "owner")) {
        xcb_set_selection_owner(c, win, tray, XCB_CURRENT_TIME);
        // a reply: the X server has done the request before it, the
        // selection is ours when "owner" is printed
        free(xcb_get_selection_owner_reply(c, xcb_get_selection_owner(c, tray), NULL));
        printf("owner\n");
        fflush(stdout);
        usleep((useconds_t)(seconds * 1e6));
        return 0;
    }
    char wmclass[128];
    int n = snprintf(wmclass, sizeof wmclass, "%s%c%s", name, 0, name);
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, win, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 8, n + 1, wmclass);
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, win, XCB_ATOM_WM_NAME, XCB_ATOM_STRING, 8, strlen(name), name);
    uint32_t info[2] = {0, 1}; // _XEMBED_INFO: version 0, XEMBED_MAPPED
    xcb_atom_t xembed_info = atom(c, "_XEMBED_INFO");
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, win, xembed_info, xembed_info, 32, 2, info);

    // the tray's window, then SYSTEM_TRAY_REQUEST_DOCK
    xcb_window_t owner = XCB_NONE;
    for (int i = 0; i < 100 && owner == XCB_NONE; ++i) {
        xcb_get_selection_owner_reply_t *r = xcb_get_selection_owner_reply(c, xcb_get_selection_owner(c, tray), NULL);
        owner = r ? r->owner : XCB_NONE;
        free(r);
        if (owner == XCB_NONE)
            usleep(100000);
    }
    if (owner == XCB_NONE) {
        fprintf(stderr, "x11-trayicon: no tray\n");
        return 2;
    }
    xcb_client_message_event_t cm;
    memset(&cm, 0, sizeof cm);
    cm.response_type = XCB_CLIENT_MESSAGE;
    cm.format = 32;
    cm.window = owner;
    cm.type = atom(c, "_NET_SYSTEM_TRAY_OPCODE");
    cm.data.data32[0] = XCB_CURRENT_TIME;
    cm.data.data32[1] = 0; // SYSTEM_TRAY_REQUEST_DOCK
    cm.data.data32[2] = win;
    xcb_send_event(c, 0, owner, XCB_EVENT_MASK_NO_EVENT, (const char *)&cm);
    xcb_flush(c);
    printf("docked 0x%x\n", win);
    fflush(stdout);

    for (double t = 0; t < seconds; t += 0.05) {
        usleep(50000);
        xcb_generic_event_t *ev;
        while ((ev = xcb_poll_for_event(c))) {
            if ((ev->response_type & 0x7f) == XCB_BUTTON_PRESS) {
                printf("button %d\n", ((xcb_button_press_event_t *)ev)->detail);
                fflush(stdout);
            }
            free(ev);
        }
        if (green) {
            green = 0;
            uint32_t px = 0x00ff00;
            xcb_change_window_attributes(c, win, XCB_CW_BACK_PIXEL, &px);
            xcb_clear_area(c, 0, win, 0, 0, 0, 0);
            xcb_flush(c);
        }
        if (xcb_connection_has_error(c))
            return 0;
    }
    xcb_disconnect(c);
    return 0;
}
