// x11-selfmove.c - an X11 client that moves its own undecorated window with
// the mouse, like gkrellm: on a left button press it keeps the pointer's
// offset into the window, on every motion with the button held it asks the
// X server for the pointer's root position (QueryPointer) and moves the
// window there minus that offset. Prints "move X Y" for every move it asks
// for and "press B at X Y" for presses; runs until killed.
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xcb/xcb.h>

static xcb_atom_t atom(xcb_connection_t *c, const char *name) {
    xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(c, xcb_intern_atom(c, 0, strlen(name), name), NULL);
    xcb_atom_t a = r ? r->atom : XCB_ATOM_NONE;
    free(r);
    return a;
}

int main(void) {
    xcb_connection_t *c = xcb_connect(NULL, NULL);
    if (xcb_connection_has_error(c)) {
        fprintf(stderr, "cannot connect to X\n");
        return 1;
    }
    xcb_screen_t *scr = xcb_setup_roots_iterator(xcb_get_setup(c)).data;
    xcb_window_t w = xcb_generate_id(c);
    uint32_t vals[] = {0x3366cc, XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE |
                                     XCB_EVENT_MASK_BUTTON_1_MOTION};
    xcb_create_window(c, XCB_COPY_FROM_PARENT, w, scr->root, 0, 0, 200, 300, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT,
                      scr->root_visual, XCB_CW_BACK_PIXEL | XCB_CW_EVENT_MASK, vals);
    const char *name = "selfmove";
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, w, XCB_ATOM_WM_NAME, XCB_ATOM_STRING, 8, strlen(name), name);
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, w, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 8, 18,
                        "selfmove\0selfmove\0");
    // no decorations (Motif hints), as gkrellm asks
    xcb_atom_t motif = atom(c, "_MOTIF_WM_HINTS");
    uint32_t mh[5] = {2, 0, 0, 0, 0};
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, w, motif, motif, 32, 5, mh);
    xcb_map_window(c, w);
    xcb_flush(c);
    setvbuf(stdout, NULL, _IOLBF, 0);
    int offX = 0, offY = 0, moving = 0;
    xcb_generic_event_t *ev;
    while ((ev = xcb_wait_for_event(c))) {
        switch (ev->response_type & 0x7f) {
        case XCB_BUTTON_PRESS: {
            xcb_button_press_event_t *b = (xcb_button_press_event_t *)ev;
            printf("press %d at %d %d\n", b->detail, b->event_x, b->event_y);
            if (b->detail == 1) {
                offX = b->event_x;
                offY = b->event_y;
                moving = 1;
            }
            break;
        }
        case XCB_BUTTON_RELEASE:
            moving = 0;
            break;
        case XCB_MOTION_NOTIFY: {
            if (!moving)
                break;
            xcb_query_pointer_reply_t *p = xcb_query_pointer_reply(c, xcb_query_pointer(c, scr->root), NULL);
            if (!p)
                break;
            uint32_t xy[] = {(uint32_t)(p->root_x - offX), (uint32_t)(p->root_y - offY)};
            printf("move %d %d\n", (int)p->root_x - offX, (int)p->root_y - offY);
            free(p);
            xcb_configure_window(c, w, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, xy);
            xcb_flush(c);
            break;
        }
        }
        free(ev);
    }
    return 0;
}
