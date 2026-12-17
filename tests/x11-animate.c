// x11-animate.c - an X11 client that redraws continuously (like Steam's
// animated UI) for tests of the configure handling while resizing.
//
//   x11-animate SECONDS [NAME]
//
// Prints "NAME presses P releases R" (mouse buttons it got) when done, and
// with X11_ANIMATE_KEYS=1 also "NAME tabs T" (Tab key presses it got).
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <xcb/xcb.h>

static double now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

int main(int argc, char **argv) {
    double seconds = argc > 1 ? atof(argv[1]) : 10;
    const char *name = argc > 2 ? argv[2] : "animate";
    long presses = 0, releases = 0, tabs = 0;
    int count_keys = getenv("X11_ANIMATE_KEYS") != NULL;
    xcb_connection_t *c = xcb_connect(NULL, NULL);
    if (xcb_connection_has_error(c))
        return 1;
    xcb_screen_t *scr = xcb_setup_roots_iterator(xcb_get_setup(c)).data;
    xcb_window_t win = xcb_generate_id(c);
    uint32_t vals[] = {scr->black_pixel, XCB_EVENT_MASK_STRUCTURE_NOTIFY | XCB_EVENT_MASK_EXPOSURE |
                                             XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE |
                                             XCB_EVENT_MASK_KEY_PRESS | XCB_EVENT_MASK_FOCUS_CHANGE};
    xcb_create_window(c, XCB_COPY_FROM_PARENT, win, scr->root, 50, 50, 400, 300, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT,
                      scr->root_visual, XCB_CW_BACK_PIXEL | XCB_CW_EVENT_MASK, vals);
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, win, XCB_ATOM_WM_NAME, XCB_ATOM_STRING, 8, strlen(name), name);
    char cls[128];
    int n = snprintf(cls, sizeof cls, "%s%c%s", name, 0, name);
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, win, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 8, n + 1, cls);
    xcb_gcontext_t gc = xcb_generate_id(c);
    xcb_create_gc(c, gc, win, XCB_GC_FOREGROUND, &scr->white_pixel);
    xcb_map_window(c, win);
    xcb_flush(c);
    int w = 400, h = 300, frame = 0;
    double end = now() + seconds;
    while (now() < end) {
        xcb_generic_event_t *ev;
        while ((ev = xcb_poll_for_event(c))) {
            if ((ev->response_type & 0x7f) == XCB_BUTTON_PRESS)
                ++presses;
            if ((ev->response_type & 0x7f) == XCB_BUTTON_RELEASE)
                ++releases;
            if ((ev->response_type & 0x7f) == XCB_KEY_PRESS && ((xcb_key_press_event_t *)ev)->detail == 23)
                ++tabs; // keycode 23: Tab
            if ((ev->response_type & 0x7f) == XCB_CONFIGURE_NOTIFY) {
                xcb_configure_notify_event_t *cn = (xcb_configure_notify_event_t *)ev;
                w = cn->width;
                h = cn->height;
            }
            free(ev);
        }
        if (xcb_connection_has_error(c))
            break;
        // a moving bar: every frame changes the window contents
        uint32_t fg = (frame & 1) ? scr->white_pixel : scr->black_pixel;
        xcb_change_gc(c, gc, XCB_GC_FOREGROUND, &fg);
        xcb_rectangle_t r = {0, 0, (uint16_t)w, (uint16_t)h};
        xcb_poly_fill_rectangle(c, win, gc, 1, &r);
        xcb_flush(c);
        ++frame;
        usleep(8000);
    }
    printf("%s presses %ld releases %ld\n", name, presses, releases);
    if (count_keys)
        printf("%s tabs %ld\n", name, tabs);
    xcb_disconnect(c);
    return 0;
}
