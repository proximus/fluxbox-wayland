// tearing-client.c - a window that draws a new frame at every frame
// callback, like a game, and asks for its frames to be shown at once
// (tearing-control-v1, vsync off) or at the refresh: for tests/tearing.sh.
//
//   tearing-client async|vsync [TITLE]
//
// Runs until closed or killed.
// Part of fluxbox-wayland. MIT license, see COPYING.
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

#include "tearing-control-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct xdg_wm_base *wm_base;
static struct wp_tearing_control_manager_v1 *tearing;
static struct wl_surface *surface;
static int width = 320, height = 200;
static uint32_t shade;

static void global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    if (!strcmp(iface, wl_compositor_interface.name))
        compositor = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, wl_shm_interface.name))
        shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, xdg_wm_base_interface.name))
        wm_base = wl_registry_bind(r, name, &xdg_wm_base_interface, 1);
    else if (!strcmp(iface, wp_tearing_control_manager_v1_interface.name))
        tearing = wl_registry_bind(r, name, &wp_tearing_control_manager_v1_interface, 1);
}
static void global_remove(void *d, struct wl_registry *r, uint32_t name) {}
static const struct wl_registry_listener registry_listener = {global, global_remove};

static void ping(void *d, struct xdg_wm_base *b, uint32_t serial) { xdg_wm_base_pong(b, serial); }
static const struct xdg_wm_base_listener wm_base_listener = {ping};

static void draw(void);
static void frame_done(void *d, struct wl_callback *cb, uint32_t t) {
    wl_callback_destroy(cb);
    draw();
}
static const struct wl_callback_listener frame_listener = {frame_done};

static void draw(void) {
    int stride = width * 4, size = stride * height;
    int fd = memfd_create("tearing", 0);
    if (fd < 0 || ftruncate(fd, size) < 0)
        exit(1);
    uint32_t *px = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    shade = (shade + 8) & 0xff;
    for (int i = 0; i < width * height; ++i)
        px[i] = 0xff000000 | shade << 8;
    munmap(px, size);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    struct wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, width, height, stride, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    wl_surface_attach(surface, b, 0, 0);
    wl_surface_damage(surface, 0, 0, width, height);
    wl_callback_add_listener(wl_surface_frame(surface), &frame_listener, NULL);
    wl_surface_commit(surface);
}

static int drawing;
static void xs_configure(void *d, struct xdg_surface *s, uint32_t serial) {
    xdg_surface_ack_configure(s, serial);
    if (!drawing) {
        drawing = 1;
        draw(); // then at every frame callback
    }
}
static const struct xdg_surface_listener xs_listener = {xs_configure};
static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) {
    if (w > 0)
        width = w;
    if (h > 0)
        height = h;
}
static void top_close(void *d, struct xdg_toplevel *t) { exit(0); }
static const struct xdg_toplevel_listener top_listener = {top_configure, top_close};

int main(int argc, char **argv) {
    if (argc < 2)
        return 2;
    int async = !strcmp(argv[1], "async");
    const char *title = argc > 2 ? argv[2] : "tearing";
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy)
        return 1;
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &registry_listener, NULL);
    wl_display_roundtrip(dpy);
    if (!compositor || !shm || !wm_base || !tearing) {
        fprintf(stderr, "tearing-client: a protocol is missing\n");
        return 1;
    }
    xdg_wm_base_add_listener(wm_base, &wm_base_listener, NULL);
    surface = wl_compositor_create_surface(compositor);
    struct wp_tearing_control_v1 *tc = wp_tearing_control_manager_v1_get_tearing_control(tearing, surface);
    wp_tearing_control_v1_set_presentation_hint(tc, async ? WP_TEARING_CONTROL_V1_PRESENTATION_HINT_ASYNC
                                                          : WP_TEARING_CONTROL_V1_PRESENTATION_HINT_VSYNC);
    struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(wm_base, surface);
    xdg_surface_add_listener(xs, &xs_listener, NULL);
    struct xdg_toplevel *top = xdg_surface_get_toplevel(xs);
    xdg_toplevel_add_listener(top, &top_listener, NULL);
    xdg_toplevel_set_title(top, title);
    xdg_toplevel_set_app_id(top, title);
    wl_surface_commit(surface);
    while (wl_display_dispatch(dpy) >= 0)
        ;
    return 0;
}
