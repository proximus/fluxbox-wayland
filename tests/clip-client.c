// clip-client.c - copies or pastes for tests/clipboard.sh, as a window that
// gets the keyboard focus (wl_data_device, zwp_primary_selection_v1).
//
//   clip-client copy [--primary] [--secret] [--type TYPE]... DATA
//       offers DATA as each TYPE (default text/plain;charset=utf-8 and
//       text/plain), prints "copied" and stays until killed or replaced;
//       --secret also offers x-kde-passwordManagerHint (like KeePassXC);
//       --file PATH: the data is the file's contents
//   clip-client paste [--primary] [--type TYPE]
//       prints what the selection has as TYPE (default the first text type),
//       "(empty)" if there is no selection
//   clip-client types [--primary]
//       prints the offered types, one per line
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>

#include "primary-selection-unstable-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct xdg_wm_base *wm_base;
static struct wl_seat *seat;
static struct wl_data_device_manager *ddm;
static struct zwp_primary_selection_device_manager_v1 *pdm;
static struct wl_surface *surface;
static struct xdg_surface *xsurface;
static uint32_t focus_serial;
static int focused;

static const char *types[16];
static int ntypes;
static const char *data;
static size_t data_len;

// the offer of the current selection and its types
static void *offer;
static char *offer_types[64];
static int n_offer_types;
static void *pending_offer;
static char *pending_types[64];
static int n_pending_types;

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
    else if (!strcmp(iface, zwp_primary_selection_device_manager_v1_interface.name))
        pdm = wl_registry_bind(r, name, &zwp_primary_selection_device_manager_v1_interface, 1);
}
static void global_remove(void *d, struct wl_registry *r, uint32_t name) {}
static const struct wl_registry_listener registry_listener = {global, global_remove};

static void ping(void *d, struct xdg_wm_base *b, uint32_t serial) { xdg_wm_base_pong(b, serial); }
static const struct xdg_wm_base_listener wm_base_listener = {ping};

static void draw(int w, int h) {
    int stride = w * 4, size = stride * h;
    int fd = memfd_create("clip", 0);
    if (fd < 0 || ftruncate(fd, size) < 0)
        exit(1);
    uint32_t *px = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    for (int i = 0; i < w * h; ++i)
        px[i] = 0xff808080;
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
    draw(200, 100);
}
static const struct xdg_surface_listener xs_listener = {xs_configure};
static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) {}
static void top_close(void *d, struct xdg_toplevel *t) { exit(0); }
static const struct xdg_toplevel_listener top_listener = {top_configure, top_close};

// the keyboard: only its focus (the serial a selection is set with)
static void kb_keymap(void *d, struct wl_keyboard *k, uint32_t f, int32_t fd, uint32_t size) { close(fd); }
static void kb_enter(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s, struct wl_array *keys) {
    focus_serial = serial;
    focused = 1;
}
static void kb_leave(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s) {}
static void kb_key(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t t, uint32_t key, uint32_t st) {}
static void kb_mods(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t a, uint32_t b, uint32_t c, uint32_t g) {}
static const struct wl_keyboard_listener kb_listener = {kb_keymap, kb_enter, kb_leave, kb_key, kb_mods};

static void add_pending_type(const char *t) {
    if (n_pending_types < 64)
        pending_types[n_pending_types++] = strdup(t);
}
static void take_offer(void *o) {
    for (int i = 0; i < n_offer_types; ++i)
        free(offer_types[i]);
    n_offer_types = 0;
    offer = o;
    if (o && o == pending_offer) {
        memcpy(offer_types, pending_types, sizeof(char *) * n_pending_types);
        n_offer_types = n_pending_types;
        n_pending_types = 0;
        pending_offer = NULL;
    }
}

// wl_data_offer / wl_data_device
static void dof_offer(void *d, struct wl_data_offer *o, const char *t) { add_pending_type(t); }
static void dof_actions(void *d, struct wl_data_offer *o, uint32_t a) {}
static void dof_action(void *d, struct wl_data_offer *o, uint32_t a) {}
static const struct wl_data_offer_listener dof_listener = {dof_offer, dof_actions, dof_action};
static void dd_offer(void *d, struct wl_data_device *dd, struct wl_data_offer *o) {
    n_pending_types = 0;
    pending_offer = o;
    wl_data_offer_add_listener(o, &dof_listener, NULL);
}
static void dd_enter(void *d, struct wl_data_device *dd, uint32_t s, struct wl_surface *sf, wl_fixed_t x,
                     wl_fixed_t y, struct wl_data_offer *o) {}
static void dd_leave(void *d, struct wl_data_device *dd) {}
static void dd_motion(void *d, struct wl_data_device *dd, uint32_t t, wl_fixed_t x, wl_fixed_t y) {}
static void dd_drop(void *d, struct wl_data_device *dd) {}
static int use_primary;
static void dd_selection(void *d, struct wl_data_device *dd, struct wl_data_offer *o) {
    if (!use_primary)
        take_offer(o);
}
static const struct wl_data_device_listener dd_listener = {dd_offer, dd_enter, dd_leave, dd_motion, dd_drop,
                                                           dd_selection};

// the primary selection
static void pof_offer(void *d, struct zwp_primary_selection_offer_v1 *o, const char *t) { add_pending_type(t); }
static const struct zwp_primary_selection_offer_v1_listener pof_listener = {pof_offer};
static void pd_offer(void *d, struct zwp_primary_selection_device_v1 *pd, struct zwp_primary_selection_offer_v1 *o) {
    n_pending_types = 0;
    pending_offer = o;
    zwp_primary_selection_offer_v1_add_listener(o, &pof_listener, NULL);
}
static void pd_selection(void *d, struct zwp_primary_selection_device_v1 *pd,
                         struct zwp_primary_selection_offer_v1 *o) {
    if (use_primary)
        take_offer(o);
}
static const struct zwp_primary_selection_device_v1_listener pd_listener = {pd_offer, pd_selection};

// what we copied: each type gets DATA ("secret" for the password hint)
static void send_data(const char *type, int fd) {
    int hint = !strcmp(type, "x-kde-passwordManagerHint");
    const char *s = hint ? "secret" : data;
    size_t n = hint ? 6 : data_len, off = 0;
    while (off < n) {
        ssize_t w = write(fd, s + off, n - off);
        if (w <= 0)
            break;
        off += (size_t)w;
    }
    close(fd);
}
static void ds_target(void *d, struct wl_data_source *s, const char *t) {}
static void ds_send(void *d, struct wl_data_source *s, const char *t, int32_t fd) { send_data(t, fd); }
static void ds_cancelled(void *d, struct wl_data_source *s) {
    printf("replaced\n");
    fflush(stdout);
    exit(0);
}
static const struct wl_data_source_listener ds_listener = {ds_target, ds_send, ds_cancelled};
static void ps_send(void *d, struct zwp_primary_selection_source_v1 *s, const char *t, int32_t fd) { send_data(t, fd); }
static void ps_cancelled(void *d, struct zwp_primary_selection_source_v1 *s) {
    printf("replaced\n");
    fflush(stdout);
    exit(0);
}
static const struct zwp_primary_selection_source_v1_listener ps_listener = {ps_send, ps_cancelled};

static int is_text(const char *t) {
    return !strncmp(t, "text/", 5) || !strcmp(t, "UTF8_STRING") || !strcmp(t, "STRING") || !strcmp(t, "TEXT");
}

int main(int argc, char **argv) {
    if (argc < 2)
        return 2;
    const char *mode = argv[1];
    int secret = 0;
    for (int i = 2; i < argc; ++i) {
        if (!strcmp(argv[i], "--primary"))
            use_primary = 1;
        else if (!strcmp(argv[i], "--secret"))
            secret = 1;
        else if (!strcmp(argv[i], "--type") && i + 1 < argc && ntypes < 15)
            types[ntypes++] = argv[++i];
        else if (!strcmp(argv[i], "--file") && i + 1 < argc) {
            FILE *f = fopen(argv[++i], "rb");
            if (!f)
                return 2;
            fseek(f, 0, SEEK_END);
            long n = ftell(f);
            fseek(f, 0, SEEK_SET);
            char *b = malloc(n > 0 ? (size_t)n : 1);
            data_len = fread(b, 1, n > 0 ? (size_t)n : 0, f);
            fclose(f);
            data = b;
        } else {
            data = argv[i];
            data_len = strlen(data);
        }
    }
    if (!strcmp(mode, "copy") && !data)
        return 2;
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy)
        return 1;
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &registry_listener, NULL);
    wl_display_roundtrip(dpy);
    if (!compositor || !shm || !wm_base || !seat || !ddm || (use_primary && !pdm))
        return 1;
    xdg_wm_base_add_listener(wm_base, &wm_base_listener, NULL);
    struct wl_keyboard *kb = wl_seat_get_keyboard(seat);
    wl_keyboard_add_listener(kb, &kb_listener, NULL);
    struct wl_data_device *dd = wl_data_device_manager_get_data_device(ddm, seat);
    wl_data_device_add_listener(dd, &dd_listener, NULL);
    struct zwp_primary_selection_device_v1 *pd = NULL;
    if (pdm) {
        pd = zwp_primary_selection_device_manager_v1_get_device(pdm, seat);
        zwp_primary_selection_device_v1_add_listener(pd, &pd_listener, NULL);
    }
    surface = wl_compositor_create_surface(compositor);
    xsurface = xdg_wm_base_get_xdg_surface(wm_base, surface);
    xdg_surface_add_listener(xsurface, &xs_listener, NULL);
    struct xdg_toplevel *top = xdg_surface_get_toplevel(xsurface);
    xdg_toplevel_add_listener(top, &top_listener, NULL);
    xdg_toplevel_set_title(top, "clip");
    xdg_toplevel_set_app_id(top, "clip");
    wl_surface_commit(surface);

    // the keyboard focus (the compositor focuses a new window), up to 5 s
    struct timespec t0, t;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    while (!focused) {
        if (wl_display_dispatch_timeout(dpy, &(struct timespec){0, 100000000}) < 0)
            return 1;
        clock_gettime(CLOCK_MONOTONIC, &t);
        if (t.tv_sec - t0.tv_sec > 5) {
            fprintf(stderr, "clip-client: no keyboard focus\n");
            return 1;
        }
    }
    wl_display_roundtrip(dpy); // the selection comes with the focus

    if (!strcmp(mode, "copy")) {
        if (!ntypes) {
            types[ntypes++] = "text/plain;charset=utf-8";
            types[ntypes++] = "text/plain";
        }
        if (secret)
            types[ntypes++] = "x-kde-passwordManagerHint";
        if (use_primary) {
            struct zwp_primary_selection_source_v1 *src = zwp_primary_selection_device_manager_v1_create_source(pdm);
            zwp_primary_selection_source_v1_add_listener(src, &ps_listener, NULL);
            for (int i = 0; i < ntypes; ++i)
                zwp_primary_selection_source_v1_offer(src, types[i]);
            zwp_primary_selection_device_v1_set_selection(pd, src, focus_serial);
        } else {
            struct wl_data_source *src = wl_data_device_manager_create_data_source(ddm);
            wl_data_source_add_listener(src, &ds_listener, NULL);
            for (int i = 0; i < ntypes; ++i)
                wl_data_source_offer(src, types[i]);
            wl_data_device_set_selection(dd, src, focus_serial);
        }
        wl_display_roundtrip(dpy);
        printf("copied\n");
        fflush(stdout);
        while (wl_display_dispatch(dpy) >= 0) {
        }
        return 0;
    }

    if (!strcmp(mode, "types")) {
        for (int i = 0; i < n_offer_types; ++i)
            printf("%s\n", offer_types[i]);
        return 0;
    }

    // paste
    if (!offer) {
        printf("(empty)\n");
        return 0;
    }
    const char *type = ntypes ? types[0] : NULL;
    for (int i = 0; !type && i < n_offer_types; ++i)
        if (is_text(offer_types[i]))
            type = offer_types[i];
    if (!type) {
        printf("(no such type)\n");
        return 0;
    }
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) < 0)
        return 1;
    if (use_primary)
        zwp_primary_selection_offer_v1_receive(offer, type, fds[1]);
    else
        wl_data_offer_receive(offer, type, fds[1]);
    close(fds[1]);
    wl_display_flush(dpy);
    char buf[65536];
    ssize_t n;
    size_t total = 0;
    while ((n = read(fds[0], buf, sizeof buf)) > 0) {
        fwrite(buf, 1, (size_t)n, stdout);
        total += (size_t)n;
    }
    close(fds[0]);
    if (getenv("CLIP_BYTES"))
        fprintf(stderr, "%zu bytes\n", total);
    return 0;
}
