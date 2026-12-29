// fbwl-input.c - drive a wayland compositor with virtual input for tests.
//
//   fbwl-input move X Y          absolute pointer position (layout pixels)
//   fbwl-input down N | up N     press / release button N (1 left, 2 middle, 3 right)
//   fbwl-input click N           press + release
//   fbwl-input dclick N          double click
//   fbwl-input drag X1 Y1 X2 Y2 [N]   press at 1, move in steps to 2, release
//   fbwl-input fastdrag X1 Y1 X2 Y2 STEPS   left drag in STEPS motions 1 ms apart (1000 Hz mouse)
//   fbwl-input scroll DY         wheel clicks (negative = up)
//   fbwl-input wait MS           pause (buttons stay pressed until "up" or exit)
//   fbwl-input key COMBO         e.g. "Mod1+Tab", "Control+Mod1+Right", "Return", "a"
//   fbwl-input keydown COMBO / keyup COMBO
//   fbwl-input type TEXT         type plain ascii text
//   fbwl-input keycode N         press and release X keycode N (evdev + 8)
// Several commands may be chained with ";" as separate arguments.
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#define _GNU_SOURCE
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

#include "virtual-keyboard-unstable-v1-client-protocol.h"
#include "wlr-virtual-pointer-unstable-v1-client-protocol.h"

static struct wl_seat *seat;
static struct zwlr_virtual_pointer_manager_v1 *vpm;
static struct zwp_virtual_keyboard_manager_v1 *vkm;
static struct zwlr_virtual_pointer_v1 *ptr;
static struct zwp_virtual_keyboard_v1 *kbd;
static struct wl_display *dpy;
static struct xkb_keymap *keymap;
static int extent_w = 0, extent_h = 0;
static struct wl_output *outputs[8];
static int noutputs;
static int out_x[8], out_y[8], out_w[8], out_h[8];

static void out_geometry(void *d, struct wl_output *o, int32_t x, int32_t y, int32_t pw, int32_t ph,
                         int32_t sub, const char *make, const char *model, int32_t tr) {
    int i = (int)(intptr_t)d;
    out_x[i] = x;
    out_y[i] = y;
}
static void out_mode(void *d, struct wl_output *o, uint32_t flags, int32_t w, int32_t h, int32_t r) {
    int i = (int)(intptr_t)d;
    if (flags & WL_OUTPUT_MODE_CURRENT) {
        out_w[i] = w;
        out_h[i] = h;
    }
}
static void out_done(void *d, struct wl_output *o) {}
static void out_scale(void *d, struct wl_output *o, int32_t s) {}
static void out_name(void *d, struct wl_output *o, const char *n) {}
static void out_desc(void *d, struct wl_output *o, const char *n) {}
static const struct wl_output_listener out_listener = {out_geometry, out_mode, out_done, out_scale, out_name, out_desc};

static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
    if (!strcmp(iface, wl_seat_interface.name))
        seat = wl_registry_bind(r, name, &wl_seat_interface, 1);
    else if (!strcmp(iface, zwlr_virtual_pointer_manager_v1_interface.name))
        vpm = wl_registry_bind(r, name, &zwlr_virtual_pointer_manager_v1_interface, 1);
    else if (!strcmp(iface, zwp_virtual_keyboard_manager_v1_interface.name))
        vkm = wl_registry_bind(r, name, &zwp_virtual_keyboard_manager_v1_interface, 1);
    else if (!strcmp(iface, wl_output_interface.name) && noutputs < 8) {
        outputs[noutputs] = wl_registry_bind(r, name, &wl_output_interface, ver < 4 ? ver : 4);
        wl_output_add_listener(outputs[noutputs], &out_listener, (void *)(intptr_t)noutputs);
        noutputs++;
    }
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t name) {}
static const struct wl_registry_listener reg_listener = {reg_global, reg_remove};

static uint32_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

static void sync_wait(int ms) {
    wl_display_roundtrip(dpy);
    usleep(ms * 1000);
}

static void move_to(int x, int y) {
    zwlr_virtual_pointer_v1_motion_absolute(ptr, now_ms(), x, y, extent_w, extent_h);
    zwlr_virtual_pointer_v1_frame(ptr);
    sync_wait(30);
}

static uint32_t btn_code(int n) {
    switch (n) {
    case 1: return BTN_LEFT;
    case 2: return BTN_MIDDLE;
    case 3: return BTN_RIGHT;
    case 8: return BTN_SIDE;
    case 9: return BTN_EXTRA;
    default: return BTN_LEFT + n - 1;
    }
}

static void button(int n, int down) {
    zwlr_virtual_pointer_v1_button(ptr, now_ms(), btn_code(n),
                                   down ? WL_POINTER_BUTTON_STATE_PRESSED : WL_POINTER_BUTTON_STATE_RELEASED);
    zwlr_virtual_pointer_v1_frame(ptr);
    sync_wait(30);
}

static void scroll(int clicks) {
    zwlr_virtual_pointer_v1_axis_source(ptr, WL_POINTER_AXIS_SOURCE_WHEEL);
    zwlr_virtual_pointer_v1_axis_discrete(ptr, now_ms(), WL_POINTER_AXIS_VERTICAL_SCROLL,
                                          wl_fixed_from_int(15 * clicks), clicks);
    zwlr_virtual_pointer_v1_frame(ptr);
    sync_wait(30);
}

// find the evdev keycode producing keysym `sym` at level 0 (or 1 for shift)
static int find_key(xkb_keysym_t sym, int *needs_shift) {
    xkb_keycode_t min = xkb_keymap_min_keycode(keymap), max = xkb_keymap_max_keycode(keymap);
    for (int level = 0; level < 2; ++level)
        for (xkb_keycode_t kc = min; kc <= max; ++kc) {
            const xkb_keysym_t *syms;
            int n = xkb_keymap_key_get_syms_by_level(keymap, kc, 0, level, &syms);
            for (int i = 0; i < n; ++i)
                if (syms[i] == sym) {
                    *needs_shift = level == 1;
                    return (int)kc - 8;
                }
        }
    return -1;
}

static uint32_t mod_mask(const char *name) {
    if (!strcasecmp(name, "shift")) return 1;
    if (!strcasecmp(name, "control") || !strcasecmp(name, "ctrl")) return 4;
    if (!strcasecmp(name, "mod1") || !strcasecmp(name, "alt")) return 8;
    if (!strcasecmp(name, "mod4") || !strcasecmp(name, "super")) return 64;
    return 0;
}

static int mod_key(uint32_t m) {
    switch (m) {
    case 1: return KEY_LEFTSHIFT;
    case 4: return KEY_LEFTCTRL;
    case 8: return KEY_LEFTALT;
    case 64: return KEY_LEFTMETA;
    }
    return -1;
}

static void key_raw(int code, int down) {
    zwp_virtual_keyboard_v1_key(kbd, now_ms(), code, down ? WL_KEYBOARD_KEY_STATE_PRESSED : WL_KEYBOARD_KEY_STATE_RELEASED);
}

// COMBO = mod+mod+key ; phase: 0 down+up, 1 down only, 2 up only
static void combo(const char *spec, int phase) {
    char buf[256];
    snprintf(buf, sizeof buf, "%s", spec);
    uint32_t mods = 0;
    char *parts[8];
    int np = 0;
    for (char *t = strtok(buf, "+"); t && np < 8; t = strtok(NULL, "+"))
        parts[np++] = t;
    if (np == 0)
        return;
    for (int i = 0; i < np - 1; ++i)
        mods |= mod_mask(parts[i]);
    xkb_keysym_t sym = xkb_keysym_from_name(parts[np - 1], XKB_KEYSYM_NO_FLAGS);
    if (sym == XKB_KEY_NoSymbol)
        sym = xkb_keysym_from_name(parts[np - 1], XKB_KEYSYM_CASE_INSENSITIVE);
    int shift = 0;
    int code = find_key(sym, &shift);
    if (code < 0) {
        fprintf(stderr, "unknown key %s\n", parts[np - 1]);
        return;
    }
    if (shift)
        mods |= 1;
    if (phase != 2) {
        for (uint32_t m = 1; m <= 64; m <<= 1)
            if (mods & m) {
                key_raw(mod_key(m), 1);
            }
        zwp_virtual_keyboard_v1_modifiers(kbd, mods, 0, 0, 0);
        sync_wait(20);
        key_raw(code, 1);
        sync_wait(20);
    }
    if (phase != 1) {
        key_raw(code, 0);
        sync_wait(20);
        for (uint32_t m = 1; m <= 64; m <<= 1)
            if (mods & m)
                key_raw(mod_key(m), 0);
        if (mods)
            zwp_virtual_keyboard_v1_modifiers(kbd, 0, 0, 0, 0);
        sync_wait(30);
    }
}

int main(int argc, char **argv) {
    dpy = wl_display_connect(NULL);
    if (!dpy) {
        fprintf(stderr, "cannot connect to wayland\n");
        return 1;
    }
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_listener, NULL);
    wl_display_roundtrip(dpy);
    wl_display_roundtrip(dpy);
    if (!vpm || !vkm || !seat) {
        fprintf(stderr, "compositor lacks virtual input protocols\n");
        return 1;
    }
    for (int i = 0; i < noutputs; ++i) {
        if (out_x[i] + out_w[i] > extent_w)
            extent_w = out_x[i] + out_w[i];
        if (out_y[i] + out_h[i] > extent_h)
            extent_h = out_y[i] + out_h[i];
    }
    // coordinates are in output pixels; with a scaled output give the
    // layout size (FBWL_INPUT_EXTENT=WxH) to use layout coordinates
    if (const char *e = getenv("FBWL_INPUT_EXTENT"))
        sscanf(e, "%dx%d", &extent_w, &extent_h);
    ptr = zwlr_virtual_pointer_manager_v1_create_virtual_pointer(vpm, seat);
    kbd = zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(vkm, seat);

    struct xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    keymap = xkb_keymap_new_from_names(ctx, NULL, XKB_KEYMAP_COMPILE_NO_FLAGS);
    char *km = xkb_keymap_get_as_string(keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
    size_t len = strlen(km) + 1;
    int fd = memfd_create("keymap", MFD_CLOEXEC);
    if (ftruncate(fd, (off_t)len) < 0)
        return 1;
    void *p = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    memcpy(p, km, len);
    munmap(p, len);
    free(km); // the keymap string from xkbcommon
    zwp_virtual_keyboard_v1_keymap(kbd, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd, (uint32_t)len);
    // the compositor handles the keymap in the request: once the roundtrip
    // is back it has it (no time to wait on top)
    wl_display_roundtrip(dpy);

    for (int i = 1; i < argc; ++i) {
        const char *c = argv[i];
        if (!strcmp(c, ";"))
            continue;
        if (!strcmp(c, "move") && i + 2 < argc) {
            move_to(atoi(argv[i + 1]), atoi(argv[i + 2]));
            i += 2;
        } else if ((!strcmp(c, "down") || !strcmp(c, "up")) && i + 1 < argc) {
            button(atoi(argv[++i]), !strcmp(c, "down"));
        } else if (!strcmp(c, "click") && i + 1 < argc) {
            int b = atoi(argv[++i]);
            button(b, 1);
            button(b, 0);
        } else if (!strcmp(c, "dclick") && i + 1 < argc) {
            int b = atoi(argv[++i]);
            button(b, 1);
            button(b, 0);
            button(b, 1);
            button(b, 0);
        } else if (!strcmp(c, "drag") && i + 4 < argc) {
            int x1 = atoi(argv[i + 1]), y1 = atoi(argv[i + 2]), x2 = atoi(argv[i + 3]), y2 = atoi(argv[i + 4]);
            int b = 1;
            i += 4;
            if (i + 1 < argc && argv[i + 1][0] >= '0' && argv[i + 1][0] <= '9')
                b = atoi(argv[++i]);
            move_to(x1, y1);
            button(b, 1);
            for (int s = 1; s <= 10; ++s)
                move_to(x1 + (x2 - x1) * s / 10, y1 + (y2 - y1) * s / 10);
            button(b, 0);
        } else if (!strcmp(c, "fastdrag") && i + 5 < argc) {
            int x1 = atoi(argv[i + 1]), y1 = atoi(argv[i + 2]), x2 = atoi(argv[i + 3]), y2 = atoi(argv[i + 4]);
            int n = atoi(argv[i + 5]);
            i += 5;
            if (n < 1)
                n = 1;
            move_to(x1, y1);
            button(1, 1);
            for (int s = 1; s <= n; ++s) {
                zwlr_virtual_pointer_v1_motion_absolute(ptr, now_ms(), x1 + (x2 - x1) * s / n,
                                                        y1 + (y2 - y1) * s / n, extent_w, extent_h);
                zwlr_virtual_pointer_v1_frame(ptr);
                wl_display_flush(dpy);
                usleep(1000);
            }
            sync_wait(30);
            button(1, 0);
        } else if (!strcmp(c, "wait") && i + 1 < argc) {
            wl_display_roundtrip(dpy);
            usleep(atoi(argv[++i]) * 1000);
        } else if (!strcmp(c, "scroll") && i + 1 < argc) {
            scroll(atoi(argv[++i]));
        } else if (!strcmp(c, "key") && i + 1 < argc) {
            combo(argv[++i], 0);
        } else if (!strcmp(c, "keydown") && i + 1 < argc) {
            combo(argv[++i], 1);
        } else if (!strcmp(c, "keyup") && i + 1 < argc) {
            combo(argv[++i], 2);
        } else if (!strcmp(c, "type") && i + 1 < argc) {
            const char *t = argv[++i];
            for (; *t; ++t) {
                // the keysym's name: "%" is percent, ":" colon, " " space
                char name[64];
                xkb_keysym_t ks = xkb_utf32_to_keysym((unsigned char)*t);
                if (ks == XKB_KEY_NoSymbol || xkb_keysym_get_name(ks, name, sizeof name) <= 0)
                    snprintf(name, sizeof name, "%c", *t);
                combo(name, 0);
            }
        } else if (!strcmp(c, "keycode") && i + 1 < argc) {
            // raw X keycode (evdev code + 8), like numeric keys in the keys file
            int code = atoi(argv[++i]) - 8;
            key_raw(code, 1);
            sync_wait(20);
            key_raw(code, 0);
            sync_wait(30);
        } else if (!strcmp(c, "sleep") && i + 1 < argc) {
            usleep(atoi(argv[++i]) * 1000);
        } else {
            fprintf(stderr, "bad command %s\n", c);
            return 2;
        }
    }
    // everything sent is handled once the roundtrip is back
    wl_display_roundtrip(dpy);
    return 0;
}
