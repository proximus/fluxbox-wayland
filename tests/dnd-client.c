// dnd-client.c - drag and drop within one window, as Firefox moves its tabs,
// for tests/dnd.sh: a press on the window starts a drag whose icon is
// centred under the pointer; it prints where the drag enters ("enter main",
// or "enter icon" if the compositor took its own drag icon for what is under
// the pointer), "drop" when it is dropped on it, and the source's end
// ("finished" or "cancelled"), then quits.
//
//   dnd-client SECONDS
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#define _GNU_SOURCE
#include <fcntl.h>
#include <signal.h>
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
static struct wl_seat *seat;
static struct wl_data_device_manager *ddm;
static struct wl_data_device *dd;
static struct wl_surface *surface, *icon;
static struct wl_data_offer *offer;
static int dragging;

static void say(const char *s) {
    printf("%s\n", s);
    fflush(stdout);
}

static void global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    if (!strcmp(iface, wl_compositor_interface.name))
        compositor = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, wl_shm_interface.name))
        shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, xdg_wm_base_interface.name))
        wm_base = wl_registry_bind(r, name, &xdg_wm_base_interface, 1);
    else if (!strcmp(iface, wl_seat_interface.name) && !seat)
        seat = wl_registry_bind(r, name, &wl_seat_interface, 1);
    else if (!strcmp(iface, wl_data_device_manager_interface.name))
        ddm = wl_registry_bind(r, name, &wl_data_device_manager_interface, 3);
}
static void global_remove(void *d, struct wl_registry *r, uint32_t name) {}
static const struct wl_registry_listener registry_listener = {global, global_remove};

static struct wl_buffer *solid(int w, int h, uint32_t color) {
    int stride = w * 4, size = stride * h;
    int fd = memfd_create("dnd", 0);
    if (fd < 0 || ftruncate(fd, size) < 0)
        exit(1);
    uint32_t *px = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    for (int i = 0; i < w * h; ++i)
        px[i] = color;
    munmap(px, size);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    struct wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, w, h, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    return b;
}

static void ping(void *d, struct xdg_wm_base *b, uint32_t serial) { xdg_wm_base_pong(b, serial); }
static const struct xdg_wm_base_listener wm_base_listener = {ping};
static void xs_configure(void *d, struct xdg_surface *s, uint32_t serial) {
    xdg_surface_ack_configure(s, serial);
    wl_surface_attach(surface, solid(300, 200, 0xff806040), 0, 0);
    wl_surface_damage(surface, 0, 0, 300, 200);
    wl_surface_commit(surface);
}
static const struct xdg_surface_listener xs_listener = {xs_configure};
static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) {}
static void top_close(void *d, struct xdg_toplevel *t) { exit(0); }
static const struct xdg_toplevel_listener top_listener = {top_configure, top_close};

// the source: what is dragged
static void ds_target(void *d, struct wl_data_source *s, const char *t) {}
static void ds_send(void *d, struct wl_data_source *s, const char *t, int32_t fd) {
    if (write(fd, "dragdata", 8) < 0) {
    }
    close(fd);
}
static void ds_cancelled(void *d, struct wl_data_source *s) {
    say("cancelled");
    exit(0);
}
static void ds_drop_performed(void *d, struct wl_data_source *s) { say("drop performed"); }
static void ds_finished(void *d, struct wl_data_source *s) {
    say("finished");
    exit(0);
}
static void ds_action(void *d, struct wl_data_source *s, uint32_t a) {}
static const struct wl_data_source_listener ds_listener = {ds_target, ds_send, ds_cancelled, ds_drop_performed,
                                                           ds_finished, ds_action};

// the pointer: a press starts the drag
static void p_enter(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s, wl_fixed_t x, wl_fixed_t y) {}
static void p_leave(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s) {}
static void p_motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t x, wl_fixed_t y) {}
static void p_button(void *d, struct wl_pointer *p, uint32_t serial, uint32_t t, uint32_t button, uint32_t state) {
    if (state != WL_POINTER_BUTTON_STATE_PRESSED || dragging)
        return;
    dragging = 1;
    struct wl_data_source *src = wl_data_device_manager_create_data_source(ddm);
    wl_data_source_add_listener(src, &ds_listener, NULL);
    wl_data_source_offer(src, "text/plain");
    wl_data_source_set_actions(src, WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE);
    icon = wl_compositor_create_surface(compositor);
    wl_data_device_start_drag(dd, src, surface, icon, serial);
    // centred under the pointer, like Firefox' tab
    wl_surface_attach(icon, solid(48, 48, 0xc0ffffff), -24, -24);
    wl_surface_damage(icon, 0, 0, 48, 48);
    wl_surface_commit(icon);
    say("drag started");
}
static void p_axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t a, wl_fixed_t v) {}
static const struct wl_pointer_listener pointer_listener = {p_enter, p_leave, p_motion, p_button, p_axis};

// the destination: the same window
static void dof_offer(void *d, struct wl_data_offer *o, const char *t) {}
static void dof_actions(void *d, struct wl_data_offer *o, uint32_t a) {}
static void dof_action(void *d, struct wl_data_offer *o, uint32_t a) {}
static const struct wl_data_offer_listener dof_listener = {dof_offer, dof_actions, dof_action};
static void dd_data_offer(void *d, struct wl_data_device *dev, struct wl_data_offer *o) {
    wl_data_offer_add_listener(o, &dof_listener, NULL);
}
static void dd_enter(void *d, struct wl_data_device *dev, uint32_t serial, struct wl_surface *s, wl_fixed_t x,
                     wl_fixed_t y, struct wl_data_offer *o) {
    say(s == surface ? "enter main" : s == icon ? "enter icon" : "enter other");
    offer = o;
    if (o) {
        wl_data_offer_accept(o, serial, "text/plain");
        wl_data_offer_set_actions(o, WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE, WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE);
    }
}
static void dd_leave(void *d, struct wl_data_device *dev) { offer = NULL; }
static void dd_motion(void *d, struct wl_data_device *dev, uint32_t t, wl_fixed_t x, wl_fixed_t y) {}
static void dd_drop(void *d, struct wl_data_device *dev) {
    say("drop");
    if (!offer)
        return;
    int fds[2];
    if (pipe(fds) < 0)
        return;
    wl_data_offer_receive(offer, "text/plain", fds[1]);
    close(fds[1]);
    wl_data_offer_finish(offer);
    close(fds[0]);
}
static void dd_selection(void *d, struct wl_data_device *dev, struct wl_data_offer *o) {}
static const struct wl_data_device_listener dd_listener = {dd_data_offer, dd_enter, dd_leave, dd_motion, dd_drop,
                                                           dd_selection};

int main(int argc, char **argv) {
    double seconds = argc > 1 ? atof(argv[1]) : 10;
    signal(SIGPIPE, SIG_IGN); // the drop end of the data is closed unread
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy)
        return 1;
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &registry_listener, NULL);
    wl_display_roundtrip(dpy);
    if (!compositor || !shm || !wm_base || !seat || !ddm)
        return 1;
    xdg_wm_base_add_listener(wm_base, &wm_base_listener, NULL);
    struct wl_pointer *ptr = wl_seat_get_pointer(seat);
    wl_pointer_add_listener(ptr, &pointer_listener, NULL);
    dd = wl_data_device_manager_get_data_device(ddm, seat);
    wl_data_device_add_listener(dd, &dd_listener, NULL);
    surface = wl_compositor_create_surface(compositor);
    struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(wm_base, surface);
    xdg_surface_add_listener(xs, &xs_listener, NULL);
    struct xdg_toplevel *top = xdg_surface_get_toplevel(xs);
    xdg_toplevel_add_listener(top, &top_listener, NULL);
    xdg_toplevel_set_title(top, "dnd");
    wl_surface_commit(surface);
    struct timespec t0, t;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    while (wl_display_dispatch_timeout(dpy, &(struct timespec){0, 50000000}) >= 0) {
        clock_gettime(CLOCK_MONOTONIC, &t);
        if ((t.tv_sec - t0.tv_sec) + (t.tv_nsec - t0.tv_nsec) / 1e9 > seconds)
            break;
    }
    say("timeout");
    return 0;
}
