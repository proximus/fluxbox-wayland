// x11-icon.c - an X11 window with a window icon (_NET_WM_ICON) for
// tests/icons.sh:
//
//   x11-icon SECONDS CLASS [none | dock [WxH] | fullscreen]
//
// The icon is pure red, as 16x16 and 32x32; with "none" the window has no
// icon (the window manager finds one by its class). With "dock" it is a dock
// app for the slit (WM_HINTS initial state Withdrawn, like gkrellm -w), WxH
// big (default 64x64), and asks for a new size when it gets SIGUSR1 (twice
// as high). The window itself is grey. Prints the window id ("0x...").
// SIGUSR2 sets the urgency hint (WM_HINTS UrgencyHint, like xterm's bell).
// With "fullscreen" it asks for _NET_WM_STATE_FULLSCREEN before it maps, by
// a client message to the root window (like SDL games, e.g. Dota 2).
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

static volatile sig_atomic_t grow, urgent;
static void on_usr1(int sig) { grow = 1; }
static void on_usr2(int sig) { urgent = 1; }

int main(int argc, char **argv) {
    double seconds = argc > 1 ? atof(argv[1]) : 5;
    const char *cls = argc > 2 ? argv[2] : "x11-icon";
    int dock = argc > 3 && !strcmp(argv[3], "dock");
    int fullscreen = argc > 3 && !strcmp(argv[3], "fullscreen");
    int with_icon = !(argc > 3 && (!strcmp(argv[3], "none") || dock));
    int w = dock ? 64 : 300, h = dock ? 64 : 200;
    if (dock && argc > 4)
        sscanf(argv[4], "%dx%d", &w, &h);
    signal(SIGUSR1, on_usr1);
    signal(SIGUSR2, on_usr2);
    xcb_connection_t *c = xcb_connect(NULL, NULL);
    if (xcb_connection_has_error(c))
        return 1;
    xcb_screen_t *scr = xcb_setup_roots_iterator(xcb_get_setup(c)).data;
    uint32_t values[] = {0x808080};
    xcb_window_t win = xcb_generate_id(c);
    xcb_create_window(c, XCB_COPY_FROM_PARENT, win, scr->root, 0, 0, w, h, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT,
                      scr->root_visual, XCB_CW_BACK_PIXEL, values);
    if (dock) {
        // WM_HINTS: flags StateHint, initial_state WithdrawnState (0)
        uint32_t hints[9] = {2, 0, 0, 0, 0, 0, 0, 0, 0};
        xcb_change_property(c, XCB_PROP_MODE_REPLACE, win, XCB_ATOM_WM_HINTS, XCB_ATOM_WM_HINTS, 32, 9, hints);
    }
    // WM_CLASS: instance and class, each NUL terminated
    char wmclass[256];
    int n = snprintf(wmclass, sizeof wmclass, "%s%c%s", cls, 0, cls);
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, win, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 8, n + 1, wmclass);
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, win, XCB_ATOM_WM_NAME, XCB_ATOM_STRING, 8, strlen(cls), cls);
    if (with_icon) {
        static uint32_t icon[2 + 16 * 16 + 2 + 32 * 32];
        uint32_t *p = icon;
        for (int side = 16; side <= 32; side *= 2) {
            *p++ = side;
            *p++ = side;
            for (int i = 0; i < side * side; ++i)
                *p++ = 0xffff0000;
        }
        xcb_change_property(c, XCB_PROP_MODE_REPLACE, win, atom(c, "_NET_WM_ICON"), XCB_ATOM_CARDINAL, 32,
                            p - icon, icon);
    }
    if (fullscreen) {
        xcb_client_message_event_t ev = {0};
        ev.response_type = XCB_CLIENT_MESSAGE;
        ev.format = 32;
        ev.window = win;
        ev.type = atom(c, "_NET_WM_STATE");
        ev.data.data32[0] = 1; // _NET_WM_STATE_ADD
        ev.data.data32[1] = atom(c, "_NET_WM_STATE_FULLSCREEN");
        ev.data.data32[3] = 1; // source: an application
        xcb_send_event(c, 0, scr->root,
                       XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY,
                       (const char *)&ev);
        xcb_flush(c);
        usleep(200000);
    }
    xcb_map_window(c, win);
    xcb_flush(c);
    printf("0x%x\n", win);
    fflush(stdout);
    for (double t = 0; t < seconds; t += 0.1) {
        usleep(100000);
        xcb_generic_event_t *ev;
        while ((ev = xcb_poll_for_event(c)))
            free(ev);
        if (grow) {
            grow = 0;
            h *= 2;
            uint32_t size[] = {(uint32_t)w, (uint32_t)h};
            xcb_configure_window(c, win, XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, size);
            xcb_flush(c);
        }
        if (urgent) {
            urgent = 0;
            // WM_HINTS: flags InputHint | UrgencyHint, input True
            uint32_t hints[9] = {1 | 256, 1, 0, 0, 0, 0, 0, 0, 0};
            xcb_change_property(c, XCB_PROP_MODE_REPLACE, win, XCB_ATOM_WM_HINTS, XCB_ATOM_WM_HINTS, 32, 9, hints);
            xcb_flush(c);
        }
        if (xcb_connection_has_error(c))
            return 0;
    }
    xcb_disconnect(c);
    return 0;
}
