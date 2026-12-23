// activate-client.c - a window that asks for the focus or rings the bell,
// for tests/urgency.sh:
//
//   activate-client SECONDS [TITLE]
//       SIGUSR1: asks to be activated (xdg-activation) with the token in
//       $ACTIVATE_TOKEN, else one of its own without an input serial (not
//       trusted); SIGUSR2: rings the bell (xdg-system-bell-v1)
//   activate-client token
//       a window that, once it has the keyboard focus, gets a token with
//       that input's serial (trusted), prints it and quits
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

#include "xdg-activation-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"
#include "xdg-system-bell-v1-client-protocol.h"

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct xdg_wm_base *wm_base;
static struct wl_seat *seat;
static struct xdg_activation_v1 *activation;
static struct xdg_system_bell_v1 *bell;
static struct wl_surface *surface;
static uint32_t focus_serial;
static int focused;
static char *token;
static volatile sig_atomic_t want_activate, want_bell;

static void global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    if (!strcmp(iface, wl_compositor_interface.name))
        compositor = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, wl_shm_interface.name))
        shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, xdg_wm_base_interface.name))
        wm_base = wl_registry_bind(r, name, &xdg_wm_base_interface, 1);
    else if (!strcmp(iface, wl_seat_interface.name) && !seat)
        seat = wl_registry_bind(r, name, &wl_seat_interface, 1);
    else if (!strcmp(iface, xdg_activation_v1_interface.name))
        activation = wl_registry_bind(r, name, &xdg_activation_v1_interface, 1);
    else if (!strcmp(iface, xdg_system_bell_v1_interface.name))
        bell = wl_registry_bind(r, name, &xdg_system_bell_v1_interface, 1);
}
static void global_remove(void *d, struct wl_registry *r, uint32_t name) {}
static const struct wl_registry_listener registry_listener = {global, global_remove};

static void ping(void *d, struct xdg_wm_base *b, uint32_t serial) { xdg_wm_base_pong(b, serial); }
static const struct xdg_wm_base_listener wm_base_listener = {ping};

static void draw(int w, int h) {
    int stride = w * 4, size = stride * h;
    int fd = memfd_create("activate", 0);
    if (fd < 0 || ftruncate(fd, size) < 0)
        exit(1);
    uint32_t *px = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    for (int i = 0; i < w * h; ++i)
        px[i] = 0xff40a040;
    munmap(px, size);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    struct wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, w, h, stride, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    wl_surface_attach(surface, b, 0, 0);
    wl_surface_damage(surface, 0, 0, w, h);
    wl_surface_commit(surface);
}
static void xs_configure(void *d, struct xdg_surface *s, uint32_t serial) {
    xdg_surface_ack_configure(s, serial);
    draw(240, 160);
}
static const struct xdg_surface_listener xs_listener = {xs_configure};
static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) {}
static void top_close(void *d, struct xdg_toplevel *t) { exit(0); }
static const struct xdg_toplevel_listener top_listener = {top_configure, top_close};

static void kb_keymap(void *d, struct wl_keyboard *k, uint32_t f, int32_t fd, uint32_t size) { close(fd); }
static void kb_enter(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s, struct wl_array *keys) {
    focus_serial = serial;
    focused = 1;
}
static void kb_leave(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s) { focused = 0; }
static void kb_key(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t t, uint32_t key, uint32_t st) {}
static void kb_mods(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t a, uint32_t b, uint32_t c, uint32_t g) {}
static const struct wl_keyboard_listener kb_listener = {kb_keymap, kb_enter, kb_leave, kb_key, kb_mods};

static void token_done(void *d, struct xdg_activation_token_v1 *t, const char *tok) { token = strdup(tok); }
static const struct xdg_activation_token_v1_listener token_listener = {token_done};

static char *get_token(struct wl_display *dpy, int with_serial) {
    token = NULL;
    struct xdg_activation_token_v1 *t = xdg_activation_v1_get_activation_token(activation);
    xdg_activation_token_v1_add_listener(t, &token_listener, NULL);
    if (with_serial) {
        xdg_activation_token_v1_set_serial(t, focus_serial, seat);
        xdg_activation_token_v1_set_surface(t, surface);
    }
    xdg_activation_token_v1_commit(t);
    while (!token)
        if (wl_display_dispatch(dpy) < 0)
            exit(1);
    xdg_activation_token_v1_destroy(t);
    return token;
}

static void on_usr1(int sig) { want_activate = 1; }
static void on_usr2(int sig) { want_bell = 1; }

int main(int argc, char **argv) {
    if (argc < 2)
        return 2;
    int token_mode = !strcmp(argv[1], "token");
    double seconds = token_mode ? 10 : atof(argv[1]);
    const char *title = argc > 2 ? argv[2] : token_mode ? "token" : "activate";
    struct sigaction sa = {0};
    sa.sa_handler = on_usr1;
    sigaction(SIGUSR1, &sa, NULL);
    sa.sa_handler = on_usr2;
    sigaction(SIGUSR2, &sa, NULL);
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy)
        return 1;
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &registry_listener, NULL);
    wl_display_roundtrip(dpy);
    if (!compositor || !shm || !wm_base || !seat || !activation || !bell) {
        fprintf(stderr, "activate-client: a protocol is missing\n");
        return 1;
    }
    xdg_wm_base_add_listener(wm_base, &wm_base_listener, NULL);
    struct wl_keyboard *kb = wl_seat_get_keyboard(seat);
    wl_keyboard_add_listener(kb, &kb_listener, NULL);
    surface = wl_compositor_create_surface(compositor);
    struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(wm_base, surface);
    xdg_surface_add_listener(xs, &xs_listener, NULL);
    struct xdg_toplevel *top = xdg_surface_get_toplevel(xs);
    xdg_toplevel_add_listener(top, &top_listener, NULL);
    xdg_toplevel_set_title(top, title);
    xdg_toplevel_set_app_id(top, title);
    wl_surface_commit(surface);

    struct timespec t0, t;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (;;) {
        if (wl_display_dispatch_timeout(dpy, &(struct timespec){0, 50000000}) < 0 && errno != EINTR)
            break;
        if (token_mode && focused) {
            printf("%s\n", get_token(dpy, 1));
            fflush(stdout);
            return 0;
        }
        if (want_activate) {
            want_activate = 0;
            const char *tok = getenv("ACTIVATE_TOKEN");
            xdg_activation_v1_activate(activation, tok && *tok ? tok : get_token(dpy, 0), surface);
            wl_display_flush(dpy);
        }
        if (want_bell) {
            want_bell = 0;
            xdg_system_bell_v1_ring(bell, surface);
            wl_display_flush(dpy);
        }
        clock_gettime(CLOCK_MONOTONIC, &t);
        if ((t.tv_sec - t0.tv_sec) + (t.tv_nsec - t0.tv_nsec) / 1e9 > seconds)
            break;
    }
    return 0;
}
