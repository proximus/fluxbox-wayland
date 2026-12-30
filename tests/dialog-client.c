// dialog-client.c - a parent and its dialog in two programs, as portals and
// Flatpak programs do it, for tests/xdgdialog.sh:
//
//   dialog-client export SECONDS [TITLE]
//       a 400x300 window; exports it (xdg-foreign v2), prints "handle H"
//   dialog-client import HANDLE SECONDS [modal] [late] [v1] [TITLE]
//       a 160x100 window whose parent is the exported one (set_parent_of);
//       modal: says so (xdg-dialog-v1); late: names the parent only when
//       it gets SIGUSR1 (the test sends it once it has seen the dialog
//       shown without one); v1: xdg-foreign v1 (the handle from "export v1")
//   dialog-client export1 SECONDS [TITLE]   the same with xdg-foreign v1
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#define _GNU_SOURCE
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>

#include "xdg-dialog-v1-client-protocol.h"
#include "xdg-foreign-unstable-v1-client-protocol.h"
#include "xdg-foreign-unstable-v2-client-protocol.h"
#include "xdg-shell-client-protocol.h"

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct xdg_wm_base *wm_base;
static struct zxdg_exporter_v2 *exporter2;
static struct zxdg_importer_v2 *importer2;
static struct zxdg_exporter_v1 *exporter1;
static struct zxdg_importer_v1 *importer1;
static struct xdg_wm_dialog_v1 *wm_dialog;
static struct wl_surface *surface;
static int W = 400, H = 300, configured;
// late: SIGUSR1 came, the parent is to be named now
static volatile sig_atomic_t name_parent;
static void on_usr1(int sig) {
    (void)sig;
    name_parent = 1;
}

static void global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    if (!strcmp(iface, wl_compositor_interface.name))
        compositor = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, wl_shm_interface.name))
        shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, xdg_wm_base_interface.name))
        wm_base = wl_registry_bind(r, name, &xdg_wm_base_interface, 1);
    else if (!strcmp(iface, zxdg_exporter_v2_interface.name))
        exporter2 = wl_registry_bind(r, name, &zxdg_exporter_v2_interface, 1);
    else if (!strcmp(iface, zxdg_importer_v2_interface.name))
        importer2 = wl_registry_bind(r, name, &zxdg_importer_v2_interface, 1);
    else if (!strcmp(iface, zxdg_exporter_v1_interface.name))
        exporter1 = wl_registry_bind(r, name, &zxdg_exporter_v1_interface, 1);
    else if (!strcmp(iface, zxdg_importer_v1_interface.name))
        importer1 = wl_registry_bind(r, name, &zxdg_importer_v1_interface, 1);
    else if (!strcmp(iface, xdg_wm_dialog_v1_interface.name))
        wm_dialog = wl_registry_bind(r, name, &xdg_wm_dialog_v1_interface, 1);
}
static void global_remove(void *d, struct wl_registry *r, uint32_t name) {}
static const struct wl_registry_listener registry_listener = {global, global_remove};

static void ping(void *d, struct xdg_wm_base *b, uint32_t serial) { xdg_wm_base_pong(b, serial); }
static const struct xdg_wm_base_listener wm_base_listener = {ping};

static void draw(void) {
    int stride = W * 4, size = stride * H;
    int fd = memfd_create("dialog", 0);
    if (fd < 0 || ftruncate(fd, size) < 0)
        exit(1);
    uint32_t *px = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    for (int i = 0; i < W * H; ++i)
        px[i] = 0xff4080c0;
    munmap(px, size);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    struct wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, W, H, stride, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    wl_surface_attach(surface, b, 0, 0);
    wl_surface_damage(surface, 0, 0, W, H);
    wl_surface_commit(surface);
}
static void xs_configure(void *d, struct xdg_surface *s, uint32_t serial) {
    xdg_surface_ack_configure(s, serial);
    draw();
    configured = 1;
}
static const struct xdg_surface_listener xs_listener = {xs_configure};
static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) {
    if (w > 0 && h > 0) {
        W = w;
        H = h;
    }
}
static void top_close(void *d, struct xdg_toplevel *t) { exit(0); }
static const struct xdg_toplevel_listener top_listener = {top_configure, top_close};

static void handle2(void *d, struct zxdg_exported_v2 *e, const char *h) {
    printf("handle %s\n", h);
    fflush(stdout);
}
static const struct zxdg_exported_v2_listener exported2_listener = {handle2};
static void handle1(void *d, struct zxdg_exported_v1 *e, const char *h) {
    printf("handle %s\n", h);
    fflush(stdout);
}
static const struct zxdg_exported_v1_listener exported1_listener = {handle1};
static void destroyed2(void *d, struct zxdg_imported_v2 *i) {
    printf("parent gone\n");
    fflush(stdout);
}
static const struct zxdg_imported_v2_listener imported2_listener = {destroyed2};
static void destroyed1(void *d, struct zxdg_imported_v1 *i) {
    printf("parent gone\n");
    fflush(stdout);
}
static const struct zxdg_imported_v1_listener imported1_listener = {destroyed1};

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

int main(int argc, char **argv) {
    if (argc < 3)
        return 2;
    int is_export = !strcmp(argv[1], "export") || !strcmp(argv[1], "export1");
    int v1 = !strcmp(argv[1], "export1");
    const char *handle = NULL, *title = is_export ? "parent" : "dialog";
    double seconds;
    int modal = 0, late = 0, ai = 2;
    if (!is_export)
        handle = argv[ai++];
    seconds = atof(argv[ai++]);
    for (; ai < argc; ++ai) {
        if (!strcmp(argv[ai], "modal"))
            modal = 1;
        else if (!strcmp(argv[ai], "late"))
            late = 1;
        else if (!strcmp(argv[ai], "v1"))
            v1 = 1;
        else
            title = argv[ai];
    }
    if (!is_export) {
        W = 160;
        H = 100;
    }
    if (late) {
        // before the window exists, so the test's SIGUSR1 never finds the
        // default action (which would end the program)
        struct sigaction sa = {.sa_handler = on_usr1};
        sigemptyset(&sa.sa_mask);
        sigaction(SIGUSR1, &sa, NULL);
    }
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy)
        return 1;
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &registry_listener, NULL);
    wl_display_roundtrip(dpy);
    if (!compositor || !shm || !wm_base || (v1 ? !exporter1 || !importer1 : !exporter2 || !importer2) ||
        (modal && !wm_dialog)) {
        fprintf(stderr, "dialog-client: a protocol is missing\n");
        return 1;
    }
    xdg_wm_base_add_listener(wm_base, &wm_base_listener, NULL);
    surface = wl_compositor_create_surface(compositor);
    struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(wm_base, surface);
    xdg_surface_add_listener(xs, &xs_listener, NULL);
    struct xdg_toplevel *top = xdg_surface_get_toplevel(xs);
    xdg_toplevel_add_listener(top, &top_listener, NULL);
    xdg_toplevel_set_title(top, title);
    xdg_toplevel_set_app_id(top, title);
    if (modal) {
        struct xdg_dialog_v1 *dlg = xdg_wm_dialog_v1_get_xdg_dialog(wm_dialog, top);
        xdg_dialog_v1_set_modal(dlg);
    }
    static struct zxdg_imported_v2 *imp2;
    static struct zxdg_imported_v1 *imp1;
    if (!is_export) {
        if (v1) {
            imp1 = zxdg_importer_v1_import(importer1, handle);
            zxdg_imported_v1_add_listener(imp1, &imported1_listener, NULL);
        } else {
            imp2 = zxdg_importer_v2_import_toplevel(importer2, handle);
            zxdg_imported_v2_add_listener(imp2, &imported2_listener, NULL);
        }
    }
    if (!is_export && !late) {
        if (v1)
            zxdg_imported_v1_set_parent_of(imp1, surface);
        else
            zxdg_imported_v2_set_parent_of(imp2, surface);
    }
    wl_surface_commit(surface);
    while (!configured)
        if (wl_display_dispatch(dpy) < 0)
            return 1;
    if (is_export) {
        if (v1) {
            struct zxdg_exported_v1 *e = zxdg_exporter_v1_export(exporter1, surface);
            zxdg_exported_v1_add_listener(e, &exported1_listener, NULL);
        } else {
            struct zxdg_exported_v2 *e = zxdg_exporter_v2_export_toplevel(exporter2, surface);
            zxdg_exported_v2_add_listener(e, &exported2_listener, NULL);
        }
    }
    double t0 = now();
    int parented = !late;
    while (wl_display_dispatch_timeout(dpy, &(struct timespec){0, 50000000}) >= 0) {
        // the 50 ms timeout (or the signal's EINTR) brings it here soon
        if (!parented && name_parent) {
            if (v1)
                zxdg_imported_v1_set_parent_of(imp1, surface);
            else
                zxdg_imported_v2_set_parent_of(imp2, surface);
            wl_display_flush(dpy);
            parented = 1;
        }
        if (now() - t0 > seconds)
            break;
    }
    return 0;
}
