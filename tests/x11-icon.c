// x11-icon.c - an X11 window with a window icon (_NET_WM_ICON) for
// tests/icons.sh:
//
//   x11-icon SECONDS CLASS [none]
//
// The icon is pure red, as 16x16 and 32x32; with "none" the window has no
// icon (the window manager finds one by its class). The window itself is
// grey. Prints the window id ("0x...").
// Part of fluxbox-wayland. MIT license, see COPYING.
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

int main(int argc, char **argv) {
    double seconds = argc > 1 ? atof(argv[1]) : 5;
    const char *cls = argc > 2 ? argv[2] : "x11-icon";
    int with_icon = !(argc > 3 && !strcmp(argv[3], "none"));
    xcb_connection_t *c = xcb_connect(NULL, NULL);
    if (xcb_connection_has_error(c))
        return 1;
    xcb_screen_t *scr = xcb_setup_roots_iterator(xcb_get_setup(c)).data;
    xcb_window_t w = xcb_generate_id(c);
    uint32_t values[] = {0x808080};
    xcb_create_window(c, XCB_COPY_FROM_PARENT, w, scr->root, 0, 0, 300, 200, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT,
                      scr->root_visual, XCB_CW_BACK_PIXEL, values);
    // WM_CLASS: instance and class, each NUL terminated
    char wmclass[256];
    int n = snprintf(wmclass, sizeof wmclass, "%s%c%s", cls, 0, cls);
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, w, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 8, n + 1, wmclass);
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, w, XCB_ATOM_WM_NAME, XCB_ATOM_STRING, 8, strlen(cls), cls);
    if (with_icon) {
        static uint32_t icon[2 + 16 * 16 + 2 + 32 * 32];
        uint32_t *p = icon;
        for (int side = 16; side <= 32; side *= 2) {
            *p++ = side;
            *p++ = side;
            for (int i = 0; i < side * side; ++i)
                *p++ = 0xffff0000;
        }
        xcb_change_property(c, XCB_PROP_MODE_REPLACE, w, atom(c, "_NET_WM_ICON"), XCB_ATOM_CARDINAL, 32,
                            p - icon, icon);
    }
    xcb_map_window(c, w);
    xcb_flush(c);
    printf("0x%x\n", w);
    fflush(stdout);
    for (double t = 0; t < seconds; t += 0.1) {
        usleep(100000);
        xcb_generic_event_t *ev;
        while ((ev = xcb_poll_for_event(c)))
            free(ev);
        if (xcb_connection_has_error(c))
            return 0;
    }
    xcb_disconnect(c);
    return 0;
}
