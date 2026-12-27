// x11-position.c - an X11 client that maps a window at a position of its
// own, like "xterm -geometry +X+Y": with USPosition (us), PPosition (p) or
// no position flag (none) in WM_NORMAL_HINTS. Runs until killed.
//
//   x11-position X Y us|p|none NAME
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <xcb/xcb.h>
#include <xcb/xcb_icccm.h>

int main(int argc, char **argv) {
    if (argc < 5) {
        fprintf(stderr, "usage: x11-position X Y us|p|none NAME\n");
        return 2;
    }
    int x = atoi(argv[1]), y = atoi(argv[2]);
    const char *kind = argv[3], *name = argv[4];
    xcb_connection_t *c = xcb_connect(NULL, NULL);
    if (xcb_connection_has_error(c)) {
        fprintf(stderr, "cannot connect to X\n");
        return 1;
    }
    xcb_screen_t *scr = xcb_setup_roots_iterator(xcb_get_setup(c)).data;
    xcb_window_t w = xcb_generate_id(c);
    uint32_t vals[] = {scr->white_pixel};
    xcb_create_window(c, XCB_COPY_FROM_PARENT, w, scr->root, x, y, 300, 200, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT,
                      scr->root_visual, XCB_CW_BACK_PIXEL, vals);
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, w, XCB_ATOM_WM_NAME, XCB_ATOM_STRING, 8, strlen(name), name);
    char cls[128];
    int n = snprintf(cls, sizeof cls, "%s%c%s", name, 0, name) + 1;
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, w, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 8, n, cls);
    xcb_size_hints_t sh;
    memset(&sh, 0, sizeof sh);
    if (strcmp(kind, "us") == 0)
        xcb_icccm_size_hints_set_position(&sh, 1, x, y);
    else if (strcmp(kind, "p") == 0)
        xcb_icccm_size_hints_set_position(&sh, 0, x, y);
    xcb_icccm_size_hints_set_min_size(&sh, 50, 50);
    xcb_icccm_set_wm_normal_hints(c, w, &sh);
    xcb_map_window(c, w);
    xcb_flush(c);
    xcb_generic_event_t *ev;
    while ((ev = xcb_wait_for_event(c)))
        free(ev);
    return 0;
}
