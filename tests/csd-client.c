// csd-client.c - an xdg-shell client that draws a margin around its window
// (like the shadow of GTK/Firefox with client side decorations) and sets
// its window geometry inside it: red margin, green window.
//
//   csd-client SECONDS [MARGIN [helper|inhibit|icon|iconname NAME]]
//
// With "icon" it sets a window icon (xdg-toplevel-icon): 32x32 pure blue;
// with "iconname NAME" the icon NAME of the icon theme.
//
// With "inhibit" it asks the compositor not to switch the screen off while
// it is visible (idle-inhibit, like a video player).
//
// CSD_TITLE sets its title (default "csd"); SIGUSR1 changes it to CSD_TITLE2.
// CSD_GROW=WxH: 0.5 s after it is shown it makes itself that big (as Firefox'
// window for a dragged out tab does). CSD_DELAY=MS: a new size is drawn only
// that long after it was asked for (as a slow program, gnome-terminal).
// CSD_STATES=1: prints its states when they change ("states: max=0 full=0").
// CSD_FRAMES=1: draws only after the frame callback of its last picture
// (as GTK's frame clock); a configure that comes before is answered then.
// CSD_CONTENT=game|video|photo|none: what its window shows (content-type-v1).
// CSD_GLOBALS=1: prints the globals the compositor offers ("global wl_compositor").
// CSD_SCALE=1: asks for the fractional scale before it is shown (as mpv) and
// prints the one it has at its first configure ("scale at configure: 1.25";
// 0: none yet).
//
// With "roleless" it also has a surface without a role (as Firefox has for a
// moment for a restored window's content) that keeps committing a buffer and
// asking for frame callbacks; it prints "roleless frames: N" at the end.
//
// With "helper" it also has a small subsurface at -200,-200, outside its
// window, that keeps asking for frame callbacks (like Firefox; its drawing
// waits for them) and prints "helper frames: N" at the end.
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#define _GNU_SOURCE
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>

#include "content-type-v1-client-protocol.h"
#include "fractional-scale-v1-client-protocol.h"
#include "idle-inhibit-unstable-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"
#include "xdg-toplevel-icon-v1-client-protocol.h"

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct xdg_wm_base *wm_base;
static struct wl_surface *surface;
static struct xdg_surface *xsurface;
static int margin = 20, want_w = 300, want_h = 200;
static int drawn_w = -1, drawn_h = -1;
static double redraw_at; // CSD_DELAY: when the new size is drawn (0: none waiting)
static struct xdg_surface *delayed_xs;
static uint32_t delayed_serial; // CSD_DELAY: the configure answered when the new size is drawn
static double now_s(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}
static struct wl_subcompositor *subcompositor;
static struct zwp_idle_inhibit_manager_v1 *inhibit_manager;
static struct wl_surface *helper;
static long helper_frames;
static struct xdg_toplevel_icon_manager_v1 *icon_manager;
static struct wp_fractional_scale_manager_v1 *frac_manager;
static struct wp_content_type_manager_v1 *content_manager;
static double frac_scale; // the preferred fractional scale (0: none yet)
static void frac_preferred(void *d, struct wp_fractional_scale_v1 *f, uint32_t scale) { frac_scale = scale / 120.0; }
static const struct wp_fractional_scale_v1_listener frac_listener = {frac_preferred};
static volatile sig_atomic_t retitle;
static void on_usr1(int sig) { retitle = 1; }

static void global(void *data, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    if (getenv("CSD_GLOBALS"))
        printf("global %s\n", iface);
    if (!strcmp(iface, wl_compositor_interface.name))
        compositor = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, wl_shm_interface.name))
        shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, xdg_wm_base_interface.name))
        wm_base = wl_registry_bind(r, name, &xdg_wm_base_interface, 1);
    else if (!strcmp(iface, wl_subcompositor_interface.name))
        subcompositor = wl_registry_bind(r, name, &wl_subcompositor_interface, 1);
    else if (!strcmp(iface, zwp_idle_inhibit_manager_v1_interface.name))
        inhibit_manager = wl_registry_bind(r, name, &zwp_idle_inhibit_manager_v1_interface, 1);
    else if (!strcmp(iface, xdg_toplevel_icon_manager_v1_interface.name))
        icon_manager = wl_registry_bind(r, name, &xdg_toplevel_icon_manager_v1_interface, 1);
    else if (!strcmp(iface, wp_fractional_scale_manager_v1_interface.name))
        frac_manager = wl_registry_bind(r, name, &wp_fractional_scale_manager_v1_interface, 1);
    else if (!strcmp(iface, wp_content_type_manager_v1_interface.name))
        content_manager = wl_registry_bind(r, name, &wp_content_type_manager_v1_interface, 1);
}
static void global_remove(void *data, struct wl_registry *r, uint32_t name) {}
static const struct wl_registry_listener registry_listener = {global, global_remove};

static struct wl_buffer *solid_format(int w, int h, uint32_t color, uint32_t format) {
    int stride = w * 4, size = stride * h;
    int fd = memfd_create("csd-helper", 0);
    if (fd < 0 || ftruncate(fd, size) < 0)
        exit(1);
    uint32_t *px = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    for (int i = 0; i < w * h; ++i)
        px[i] = color;
    munmap(px, size);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    struct wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, w, h, stride, format);
    wl_shm_pool_destroy(pool);
    close(fd);
    return b;
}
static struct wl_buffer *solid(int w, int h, uint32_t color) {
    return solid_format(w, h, color, WL_SHM_FORMAT_XRGB8888);
}

static struct wl_surface *roleless;
static long roleless_frames;
static void roleless_frame(void *data, struct wl_callback *cb, uint32_t t);
static const struct wl_callback_listener roleless_frame_listener = {roleless_frame};
static void roleless_draw(void) {
    struct wl_callback *cb = wl_surface_frame(roleless);
    wl_callback_add_listener(cb, &roleless_frame_listener, NULL);
    wl_surface_attach(roleless, solid(16, 16, 0xff0000ff), 0, 0);
    wl_surface_damage(roleless, 0, 0, 16, 16);
    wl_surface_commit(roleless);
}
static void roleless_frame(void *data, struct wl_callback *cb, uint32_t t) {
    wl_callback_destroy(cb);
    ++roleless_frames;
    roleless_draw();
}

static void helper_frame(void *data, struct wl_callback *cb, uint32_t t);
static const struct wl_callback_listener helper_frame_listener = {helper_frame};
static void helper_draw(void) {
    struct wl_callback *cb = wl_surface_frame(helper);
    wl_callback_add_listener(cb, &helper_frame_listener, NULL);
    wl_surface_attach(helper, solid(10, 10, 0xff0000ff), 0, 0);
    wl_surface_damage(helper, 0, 0, 10, 10);
    wl_surface_commit(helper);
}
static void helper_frame(void *data, struct wl_callback *cb, uint32_t t) {
    wl_callback_destroy(cb);
    ++helper_frames;
    helper_draw();
}

static void ping(void *data, struct xdg_wm_base *b, uint32_t serial) { xdg_wm_base_pong(b, serial); }
static const struct xdg_wm_base_listener wm_base_listener = {ping};

// CSD_FRAMES: a frame callback asked for and not come yet; a configure
// waiting for it
static int frame_waiting, frame_dirty;
static struct xdg_surface *frame_xs;
static uint32_t frame_serial;
static void draw(void);
static void frame_done(void *data, struct wl_callback *cb, uint32_t t) {
    wl_callback_destroy(cb);
    frame_waiting = 0;
    if (!frame_dirty)
        return;
    frame_dirty = 0;
    xdg_surface_ack_configure(frame_xs, frame_serial);
    drawn_w = want_w;
    drawn_h = want_h;
    draw();
}
static const struct wl_callback_listener frame_listener = {frame_done};

static void draw(void) {
    int bw = want_w + 2 * margin, bh = want_h + 2 * margin, stride = bw * 4, size = stride * bh;
    int fd = memfd_create("csd", 0);
    if (fd < 0 || ftruncate(fd, size) < 0)
        exit(1);
    uint32_t *px = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    for (int y = 0; y < bh; ++y)
        for (int x = 0; x < bw; ++x) {
            int inside = x >= margin && x < margin + want_w && y >= margin && y < margin + want_h;
            px[y * bw + x] = inside ? 0xff00ff00 : 0xffff0000;
        }
    munmap(px, size);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    struct wl_buffer *buf = wl_shm_pool_create_buffer(pool, 0, bw, bh, stride, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    xdg_surface_set_window_geometry(xsurface, margin, margin, want_w, want_h);
    wl_surface_attach(surface, buf, 0, 0);
    wl_surface_damage(surface, 0, 0, bw, bh);
    if (getenv("CSD_FRAMES")) {
        wl_callback_add_listener(wl_surface_frame(surface), &frame_listener, NULL);
        frame_waiting = 1;
    }
    wl_surface_commit(surface);
}

static void xs_configure(void *data, struct xdg_surface *s, uint32_t serial) {
    static int first = 1;
    if (first && getenv("CSD_SCALE")) {
        printf("scale at configure: %g\n", frac_scale);
        fflush(stdout);
    }
    first = 0;
    if (getenv("CSD_FRAMES") && frame_waiting) {
        frame_xs = s;
        frame_serial = serial;
        frame_dirty = 1;
        return;
    }
    const char *delay = getenv("CSD_DELAY");
    if (delay && drawn_w >= 0 && (want_w != drawn_w || want_h != drawn_h)) {
        // a slow program: the configure is answered (acknowledged) only with
        // the picture at the new size; first a picture at the old size, as
        // programs draw when they are shown again
        if (redraw_at == 0)
            redraw_at = now_s() + atoi(delay) / 1000.0;
        delayed_xs = s;
        delayed_serial = serial;
        int sw = want_w, sh = want_h;
        want_w = drawn_w;
        want_h = drawn_h;
        draw();
        want_w = sw;
        want_h = sh;
        return;
    }
    xdg_surface_ack_configure(s, serial);
    drawn_w = want_w;
    drawn_h = want_h;
    draw();
}
static const struct xdg_surface_listener xs_listener = {xs_configure};

static void top_configure(void *data, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *states) {
    if (getenv("CSD_STATES")) {
        int max = 0, full = 0;
        uint32_t *st;
        wl_array_for_each(st, states) {
            if (*st == XDG_TOPLEVEL_STATE_MAXIMIZED)
                max = 1;
            if (*st == XDG_TOPLEVEL_STATE_FULLSCREEN)
                full = 1;
        }
        static int last = -1;
        if (max * 2 + full != last) {
            last = max * 2 + full;
            printf("states: max=%d full=%d\n", max, full);
            fflush(stdout);
        }
    }
    if (w > 0 && h > 0) {
        want_w = w;
        want_h = h;
    }
}
static void top_close(void *data, struct xdg_toplevel *t) { exit(0); }
static const struct xdg_toplevel_listener top_listener = {top_configure, top_close};

int main(int argc, char **argv) {
    double seconds = argc > 1 ? atof(argv[1]) : 5;
    if (argc > 2)
        margin = atoi(argv[2]);
    int with_helper = argc > 3 && !strcmp(argv[3], "helper");
    int with_roleless = argc > 3 && !strcmp(argv[3], "roleless");
    int with_inhibit = argc > 3 && !strcmp(argv[3], "inhibit");
    int with_icon = argc > 3 && !strcmp(argv[3], "icon");
    const char *icon_name = argc > 4 && !strcmp(argv[3], "iconname") ? argv[4] : NULL;
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy)
        return 1;
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &registry_listener, NULL);
    wl_display_roundtrip(dpy);
    if (!compositor || !shm || !wm_base)
        return 1;
    xdg_wm_base_add_listener(wm_base, &wm_base_listener, NULL);
    surface = wl_compositor_create_surface(compositor);
    if (getenv("CSD_SCALE") && frac_manager) {
        struct wp_fractional_scale_v1 *f = wp_fractional_scale_manager_v1_get_fractional_scale(frac_manager, surface);
        wp_fractional_scale_v1_add_listener(f, &frac_listener, NULL);
    }
    if (getenv("CSD_CONTENT")) {
        // what the window shows (content-type-v1), before it is shown
        const char *want = getenv("CSD_CONTENT");
        uint32_t type = !strcmp(want, "game")    ? WP_CONTENT_TYPE_V1_TYPE_GAME
                        : !strcmp(want, "video") ? WP_CONTENT_TYPE_V1_TYPE_VIDEO
                        : !strcmp(want, "photo") ? WP_CONTENT_TYPE_V1_TYPE_PHOTO
                                                 : WP_CONTENT_TYPE_V1_TYPE_NONE;
        if (!content_manager)
            return 1;
        struct wp_content_type_v1 *ct = wp_content_type_manager_v1_get_surface_content_type(content_manager, surface);
        wp_content_type_v1_set_content_type(ct, type);
    }
    xsurface = xdg_wm_base_get_xdg_surface(wm_base, surface);
    xdg_surface_add_listener(xsurface, &xs_listener, NULL);
    struct xdg_toplevel *top = xdg_surface_get_toplevel(xsurface);
    xdg_toplevel_add_listener(top, &top_listener, NULL);
    xdg_toplevel_set_title(top, getenv("CSD_TITLE") ? getenv("CSD_TITLE") : "csd");
    struct sigaction sa = {0};
    sa.sa_handler = on_usr1;
    sigaction(SIGUSR1, &sa, NULL);
    xdg_toplevel_set_app_id(top, getenv("CSD_APPID") ? getenv("CSD_APPID") : "csd");
    if (with_inhibit) {
        if (!inhibit_manager)
            return 1;
        zwp_idle_inhibit_manager_v1_create_inhibitor(inhibit_manager, surface);
    }
    if (with_icon || icon_name) {
        if (!icon_manager)
            return 1;
        struct xdg_toplevel_icon_v1 *icon = xdg_toplevel_icon_manager_v1_create_icon(icon_manager);
        if (icon_name)
            xdg_toplevel_icon_v1_set_name(icon, icon_name);
        else
            xdg_toplevel_icon_v1_add_buffer(icon, solid_format(32, 32, 0xff0000ff, WL_SHM_FORMAT_ARGB8888), 1);
        xdg_toplevel_icon_manager_v1_set_icon(icon_manager, top, icon);
        xdg_toplevel_icon_v1_destroy(icon);
    }
    if (with_roleless) {
        roleless = wl_compositor_create_surface(compositor);
        roleless_draw();
    }
    if (with_helper && subcompositor) {
        helper = wl_compositor_create_surface(compositor);
        struct wl_subsurface *sub = wl_subcompositor_get_subsurface(subcompositor, helper, surface);
        wl_subsurface_set_position(sub, -200, -200);
        wl_subsurface_set_desync(sub);
        helper_draw();
    }
    wl_surface_commit(surface);
    struct timespec t0, t;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (;;) {
        // a signal interrupts the wait: look at the flag then
        if (wl_display_dispatch_timeout(dpy, &(struct timespec){0, 100000000}) < 0 && errno != EINTR)
            break;
        if (retitle) {
            retitle = 0;
            xdg_toplevel_set_title(top, getenv("CSD_TITLE2") ? getenv("CSD_TITLE2") : "csd");
            wl_display_flush(dpy);
        }
        clock_gettime(CLOCK_MONOTONIC, &t);
        if (redraw_at > 0 && now_s() >= redraw_at) {
            redraw_at = 0;
            if (delayed_xs)
                xdg_surface_ack_configure(delayed_xs, delayed_serial);
            delayed_xs = NULL;
            drawn_w = want_w;
            drawn_h = want_h;
            draw();
            wl_display_flush(dpy);
        }
        static int grown;
        if (!grown && getenv("CSD_GROW") && (t.tv_sec - t0.tv_sec) + (t.tv_nsec - t0.tv_nsec) / 1e9 > 0.5) {
            grown = 1;
            sscanf(getenv("CSD_GROW"), "%dx%d", &want_w, &want_h);
            draw();
            wl_display_flush(dpy);
        }
        if ((t.tv_sec - t0.tv_sec) + (t.tv_nsec - t0.tv_nsec) / 1e9 > seconds)
            break;
    }
    if (with_helper) {
        printf("helper frames: %ld\n", helper_frames);
        fflush(stdout);
    }
    if (with_roleless) {
        printf("roleless frames: %ld\n", roleless_frames);
        fflush(stdout);
    }
    return 0;
}
