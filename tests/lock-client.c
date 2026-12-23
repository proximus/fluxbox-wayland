// lock-client.c - a lock screen for tests/lock.sh (ext-session-lock-v1, like
// swaylock): locks the session and shows each monitor in pure blue.
//
//   lock-client [SECONDS]
//
// SIGUSR1 unlocks and exits; killed (SIGKILL) it is gone without unlocking,
// like a crashed lock screen. A monitor that goes away loses its lock surface
// and one that comes gets one, as swaylock does. Prints "locked" once the compositor says so,
// "finished" if it refused the lock.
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

#include "ext-session-lock-v1-client-protocol.h"

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct ext_session_lock_manager_v1 *manager;
struct lock_surface {
    uint32_t name; // the wl_output global, 0: free
    struct wl_output *output;
    struct wl_surface *surface;
    struct ext_session_lock_surface_v1 *lock_surface;
};
static struct lock_surface surfaces[8];
static struct ext_session_lock_v1 *lock;
static volatile sig_atomic_t unlock_requested;
static void add_lock_surface(struct lock_surface *s);

static void global(void *data, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    if (!strcmp(iface, wl_compositor_interface.name))
        compositor = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, wl_shm_interface.name))
        shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, ext_session_lock_manager_v1_interface.name))
        manager = wl_registry_bind(r, name, &ext_session_lock_manager_v1_interface, 1);
    else if (!strcmp(iface, wl_output_interface.name))
        for (int i = 0; i < 8; ++i)
            if (!surfaces[i].name) {
                surfaces[i].name = name;
                surfaces[i].output = wl_registry_bind(r, name, &wl_output_interface, 1);
                if (lock)
                    add_lock_surface(&surfaces[i]);
                break;
            }
}
static void global_remove(void *data, struct wl_registry *r, uint32_t name) {
    for (int i = 0; i < 8; ++i)
        if (surfaces[i].name == name) {
            if (surfaces[i].lock_surface)
                ext_session_lock_surface_v1_destroy(surfaces[i].lock_surface);
            if (surfaces[i].surface)
                wl_surface_destroy(surfaces[i].surface);
            wl_output_destroy(surfaces[i].output);
            memset(&surfaces[i], 0, sizeof surfaces[i]);
        }
}
static const struct wl_registry_listener registry_listener = {global, global_remove};

static struct wl_buffer *solid(int w, int h, uint32_t color) {
    int stride = w * 4, size = stride * h;
    int fd = memfd_create("lock", 0);
    if (fd < 0 || ftruncate(fd, size) < 0)
        exit(1);
    uint32_t *px = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    for (int i = 0; i < w * h; ++i)
        px[i] = color;
    munmap(px, size);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    struct wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, w, h, stride, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    return b;
}

static void ls_configure(void *data, struct ext_session_lock_surface_v1 *ls, uint32_t serial, uint32_t w, uint32_t h) {
    struct lock_surface *s = data;
    ext_session_lock_surface_v1_ack_configure(ls, serial);
    wl_surface_attach(s->surface, solid(w ? w : 1, h ? h : 1, 0xff0000ff), 0, 0);
    wl_surface_damage(s->surface, 0, 0, w, h);
    wl_surface_commit(s->surface);
}
static const struct ext_session_lock_surface_v1_listener ls_listener = {ls_configure};

static void add_lock_surface(struct lock_surface *s) {
    s->surface = wl_compositor_create_surface(compositor);
    s->lock_surface = ext_session_lock_v1_get_lock_surface(lock, s->surface, s->output);
    ext_session_lock_surface_v1_add_listener(s->lock_surface, &ls_listener, s);
}

static void lock_locked(void *data, struct ext_session_lock_v1 *l) {
    printf("locked\n");
    fflush(stdout);
}
static void lock_finished(void *data, struct ext_session_lock_v1 *l) {
    printf("finished\n");
    fflush(stdout);
    exit(2);
}
static const struct ext_session_lock_v1_listener lock_listener = {lock_locked, lock_finished};

static void on_usr1(int sig) { unlock_requested = 1; }

int main(int argc, char **argv) {
    double seconds = argc > 1 ? atof(argv[1]) : 600;
    struct sigaction sa = {0};
    sa.sa_handler = on_usr1;
    sigaction(SIGUSR1, &sa, NULL);
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy)
        return 1;
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &registry_listener, NULL);
    wl_display_roundtrip(dpy);
    if (!compositor || !shm || !manager)
        return 1;
    lock = ext_session_lock_manager_v1_lock(manager);
    ext_session_lock_v1_add_listener(lock, &lock_listener, NULL);
    for (int i = 0; i < 8; ++i)
        if (surfaces[i].name)
            add_lock_surface(&surfaces[i]);
    wl_display_flush(dpy);
    struct timespec t0, t;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (;;) {
        // a signal interrupts the wait (EINTR): look at the flag then
        int r = wl_display_dispatch_timeout(dpy, &(struct timespec){0, 100000000});
        if (r < 0 && errno != EINTR)
            break;
        if (unlock_requested) {
            ext_session_lock_v1_unlock_and_destroy(lock);
            wl_display_roundtrip(dpy);
            printf("unlocked\n");
            fflush(stdout);
            return 0;
        }
        clock_gettime(CLOCK_MONOTONIC, &t);
        if ((t.tv_sec - t0.tv_sec) + (t.tv_nsec - t0.tv_nsec) / 1e9 > seconds)
            break;
    }
    return 0;
}
