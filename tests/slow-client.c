// slow-client.c - a window that answers configures late, like a video
// player busy drawing: for tests/configure.sh.
//
//   slow-client DELAY_MS [TITLE]
//
// The first configure is answered at once (the window is shown); later
// ones are acknowledged and drawn DELAY_MS after the first of them came,
// the newest serial at the newest size. Runs until closed or killed.
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>

#include "xdg-shell-client-protocol.h"

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct xdg_wm_base *wm_base;
static struct wl_surface *surface;
static struct xdg_surface *xsurf;
static int shown;
static int want_w = 320, want_h = 200;     // from the toplevel configure
static uint32_t pending_serial;
static int pending;
static struct timespec pending_since;

static void global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    if (!strcmp(iface, wl_compositor_interface.name))
        compositor = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, wl_shm_interface.name))
        shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, xdg_wm_base_interface.name))
        wm_base = wl_registry_bind(r, name, &xdg_wm_base_interface, 1);
}
static void global_remove(void *d, struct wl_registry *r, uint32_t name) {}
static const struct wl_registry_listener registry_listener = {global, global_remove};

static void ping(void *d, struct xdg_wm_base *b, uint32_t serial) { xdg_wm_base_pong(b, serial); }
static const struct xdg_wm_base_listener wm_base_listener = {ping};

static void draw(int w, int h) {
    int stride = w * 4, size = stride * h;
    int fd = memfd_create("slow", 0);
    if (fd < 0 || ftruncate(fd, size) < 0)
        exit(1);
    uint32_t *px = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    for (int i = 0; i < w * h; ++i)
        px[i] = 0xff4060a0;
    munmap(px, size);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    struct wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, w, h, stride, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    wl_surface_attach(surface, b, 0, 0);
    wl_surface_damage(surface, 0, 0, w, h);
    wl_surface_commit(surface);
}

static void answer(uint32_t serial) {
    xdg_surface_ack_configure(xsurf, serial);
    draw(want_w, want_h);
}

static void xs_configure(void *d, struct xdg_surface *s, uint32_t serial) {
    if (!shown) {
        shown = 1;
        answer(serial);
        return;
    }
    if (!pending)
        clock_gettime(CLOCK_MONOTONIC, &pending_since);
    pending = 1;
    pending_serial = serial;
}
static const struct xdg_surface_listener xs_listener = {xs_configure};
static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) {
    if (w > 0)
        want_w = w;
    if (h > 0)
        want_h = h;
}
static void top_close(void *d, struct xdg_toplevel *t) { exit(0); }
static const struct xdg_toplevel_listener top_listener = {top_configure, top_close};

int main(int argc, char **argv) {
    if (argc < 2)
        return 2;
    int delay_ms = atoi(argv[1]);
    const char *title = argc > 2 ? argv[2] : "slow";
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy)
        return 1;
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &registry_listener, NULL);
    wl_display_roundtrip(dpy);
    if (!compositor || !shm || !wm_base) {
        fprintf(stderr, "slow-client: a protocol is missing\n");
        return 1;
    }
    xdg_wm_base_add_listener(wm_base, &wm_base_listener, NULL);
    surface = wl_compositor_create_surface(compositor);
    xsurf = xdg_wm_base_get_xdg_surface(wm_base, surface);
    xdg_surface_add_listener(xsurf, &xs_listener, NULL);
    struct xdg_toplevel *top = xdg_surface_get_toplevel(xsurf);
    xdg_toplevel_add_listener(top, &top_listener, NULL);
    xdg_toplevel_set_title(top, title);
    xdg_toplevel_set_app_id(top, title);
    wl_surface_commit(surface);
    for (;;) {
        if (wl_display_dispatch_timeout(dpy, &(struct timespec){0, 10000000}) < 0 && errno != EINTR)
            break;
        if (pending) {
            struct timespec t;
            clock_gettime(CLOCK_MONOTONIC, &t);
            double ms = (t.tv_sec - pending_since.tv_sec) * 1e3 + (t.tv_nsec - pending_since.tv_nsec) / 1e6;
            if (ms >= delay_ms) {
                pending = 0;
                answer(pending_serial);
                wl_display_flush(dpy);
            }
        }
    }
    return 0;
}
