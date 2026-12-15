// x11-focusloop.c - an X11 client that behaves like Chromium/CEF (Steam):
// it uses the "globally active" input model (WM_TAKE_FOCUS, input hint
// false), answers WM_TAKE_FOCUS by focusing an inner window and asks to be
// activated (_NET_ACTIVE_WINDOW) whenever it gets focus. A window manager
// that re-activates an already focused window ends up in an endless loop.
//
//   x11-focusloop SECONDS [two]   prints "focus-in events: N" when done
//
// With "two" the client also maps a second top-level window and moves the
// focus to it itself, like Steam does between its windows (wlroots allows
// that within one application and reports it with a focus_in event).
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <xcb/xcb.h>
#include <xcb/xcb_icccm.h>

static xcb_atom_t atom(xcb_connection_t *c, const char *name) {
    xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(c, xcb_intern_atom(c, 0, strlen(name), name), NULL);
    xcb_atom_t a = r ? r->atom : XCB_ATOM_NONE;
    free(r);
    return a;
}

static double now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

int main(int argc, char **argv) {
    double seconds = argc > 1 ? atof(argv[1]) : 3;
    int two = argc > 2 && strcmp(argv[2], "two") == 0;
    xcb_connection_t *c = xcb_connect(NULL, NULL);
    if (xcb_connection_has_error(c)) {
        fprintf(stderr, "cannot connect to X\n");
        return 1;
    }
    xcb_screen_t *scr = xcb_setup_roots_iterator(xcb_get_setup(c)).data;
    xcb_atom_t wm_protocols = atom(c, "WM_PROTOCOLS"), wm_take_focus = atom(c, "WM_TAKE_FOCUS");
    xcb_atom_t net_active = atom(c, "_NET_ACTIVE_WINDOW");

    xcb_window_t top = xcb_generate_id(c), inner = xcb_generate_id(c);
    uint32_t mask = XCB_CW_BACK_PIXEL | XCB_CW_EVENT_MASK;
    uint32_t vals[] = {scr->white_pixel, XCB_EVENT_MASK_FOCUS_CHANGE | XCB_EVENT_MASK_STRUCTURE_NOTIFY};
    xcb_create_window(c, XCB_COPY_FROM_PARENT, top, scr->root, 100, 100, 400, 300, 0,
                      XCB_WINDOW_CLASS_INPUT_OUTPUT, scr->root_visual, mask, vals);
    xcb_create_window(c, XCB_COPY_FROM_PARENT, inner, top, 0, 0, 400, 300, 0,
                      XCB_WINDOW_CLASS_INPUT_OUTPUT, scr->root_visual, mask, vals);
    const char *title = "focusloop";
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, top, XCB_ATOM_WM_NAME, XCB_ATOM_STRING, 8, strlen(title), title);
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, top, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 8, 20,
                        "focusloop\0focusloop\0");
    // globally active input model: input hint false + WM_TAKE_FOCUS
    xcb_icccm_wm_hints_t hints;
    xcb_icccm_wm_hints_set_none(&hints);
    xcb_icccm_wm_hints_set_input(&hints, 0);
    xcb_icccm_set_wm_hints(c, top, &hints);
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, top, wm_protocols, XCB_ATOM_ATOM, 32, 1, &wm_take_focus);
    xcb_map_window(c, inner);
    xcb_map_window(c, top);
    xcb_window_t second = XCB_WINDOW_NONE;
    if (two) {
        second = xcb_generate_id(c);
        xcb_create_window(c, XCB_COPY_FROM_PARENT, second, scr->root, 520, 100, 300, 200, 0,
                          XCB_WINDOW_CLASS_INPUT_OUTPUT, scr->root_visual, mask, vals);
        xcb_change_property(c, XCB_PROP_MODE_REPLACE, second, XCB_ATOM_WM_NAME, XCB_ATOM_STRING, 8, 6, "second");
        xcb_icccm_set_wm_hints(c, second, &hints);
        xcb_change_property(c, XCB_PROP_MODE_REPLACE, second, wm_protocols, XCB_ATOM_ATOM, 32, 1, &wm_take_focus);
        xcb_map_window(c, second);
    }
    xcb_flush(c);
    long second_focus_in = 0;
    double move_focus_at = now() + 1.0; // after the window manager focused us

    long focus_in = 0, take_focus = 0, requests = 0;
    double end = now() + seconds;
    while (now() < end) {
        if (two && move_focus_at > 0 && now() >= move_focus_at) {
            // the application moves the focus to its other window itself
            xcb_set_input_focus(c, XCB_INPUT_FOCUS_PARENT, second, XCB_CURRENT_TIME);
            xcb_flush(c);
            move_focus_at = 0;
        }
        xcb_generic_event_t *ev = xcb_poll_for_event(c);
        if (!ev) {
            if (xcb_connection_has_error(c))
                break;
            usleep(2000);
            continue;
        }
        switch (ev->response_type & 0x7f) {
        case XCB_CLIENT_MESSAGE: {
            xcb_client_message_event_t *m = (xcb_client_message_event_t *)ev;
            if (m->type == wm_protocols && m->data.data32[0] == wm_take_focus) {
                ++take_focus;
                xcb_set_input_focus(c, XCB_INPUT_FOCUS_PARENT, inner, m->data.data32[1]);
                xcb_flush(c);
            }
            break;
        }
        case XCB_FOCUS_IN: {
            xcb_focus_in_event_t *f = (xcb_focus_in_event_t *)ev;
            if (f->mode != XCB_NOTIFY_MODE_NORMAL)
                break;
            ++focus_in;
            if (f->event == second) {
                // like Steam: the window that got focus asks to be active
                ++second_focus_in;
            }
            // like Chromium: on focus, ask the window manager to activate us
            xcb_client_message_event_t msg;
            memset(&msg, 0, sizeof msg);
            msg.response_type = XCB_CLIENT_MESSAGE;
            msg.format = 32;
            msg.window = f->event == second ? second : top;
            msg.type = net_active;
            msg.data.data32[0] = 1; // source: application
            msg.data.data32[1] = XCB_CURRENT_TIME;
            xcb_send_event(c, 0, scr->root,
                           XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY | XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT,
                           (const char *)&msg);
            xcb_flush(c);
            ++requests;
            break;
        }
        default:
            break;
        }
        free(ev);
    }
    printf("focus-in events: %ld, WM_TAKE_FOCUS: %ld, activation requests: %ld, second window focus-in: %ld\n",
           focus_in, take_focus, requests, second_focus_in);
    xcb_disconnect(c);
    return 0;
}
