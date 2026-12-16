// x11-pointer.c - prints the X11 screen size and where X11 sees the pointer:
//   "root WxH pointer X,Y"
// Part of fluxbox-wayland. MIT license, see COPYING.
#include <stdio.h>
#include <stdlib.h>
#include <xcb/xcb.h>

int main(void) {
    xcb_connection_t *c = xcb_connect(NULL, NULL);
    if (xcb_connection_has_error(c))
        return 1;
    xcb_screen_t *scr = xcb_setup_roots_iterator(xcb_get_setup(c)).data;
    xcb_query_pointer_reply_t *p = xcb_query_pointer_reply(c, xcb_query_pointer(c, scr->root), NULL);
    if (!p)
        return 1;
    printf("root %dx%d pointer %d,%d\n", scr->width_in_pixels, scr->height_in_pixels, p->root_x, p->root_y);
    free(p);
    xcb_disconnect(c);
    return 0;
}
