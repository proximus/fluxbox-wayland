// Input.cc - keyboard and pointer handling, interactive move/resize/tabbing.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include <libinput.h>

#include "Client.hh"
#include "CommandParser.hh"
#include "Commands.hh"
#include "InputConfig.hh"
#include "KeyboardConfig.hh"
#include "Keys.hh"
#include "LayerShell.hh"
#include "Menu.hh"
#include "VolumeSlider.hh"
#include "ResizeDirection.hh"
#include "Output.hh"
#include "ScreenIdle.hh"
#include "Tray.hh"
#include "Server.hh"
#include "Trace.hh"
#include "StringUtil.hh"
#include "Slit.hh"
#include "TextDialog.hh"
#include "Toolbar.hh"
#include "Tooltip.hh"
#include "Image.hh"
#include "SceneImage.hh"
#include "Window.hh"

extern "C" {
#include <wlr/backend/libinput.h>
}

#include <algorithm>
#include <cmath>
#include <linux/input-event-codes.h>

namespace fbwl {

namespace {

int xButton(uint32_t code) {
    switch (code) {
    case BTN_LEFT: return 1;
    case BTN_MIDDLE: return 2;
    case BTN_RIGHT: return 3;
    case BTN_SIDE: return 8;
    case BTN_EXTRA: return 9;
    case BTN_FORWARD: return 9;
    case BTN_BACK: return 8;
    default: return static_cast<int>(code - BTN_LEFT) + 1;
    }
}

const char *edgeCursor(uint32_t e) {
    switch (e) {
    case WLR_EDGE_TOP: return "n-resize";
    case WLR_EDGE_BOTTOM: return "s-resize";
    case WLR_EDGE_LEFT: return "w-resize";
    case WLR_EDGE_RIGHT: return "e-resize";
    case WLR_EDGE_TOP | WLR_EDGE_LEFT: return "nw-resize";
    case WLR_EDGE_TOP | WLR_EDGE_RIGHT: return "ne-resize";
    case WLR_EDGE_BOTTOM | WLR_EDGE_LEFT: return "sw-resize";
    case WLR_EDGE_BOTTOM | WLR_EDGE_RIGHT: return "se-resize";
    default: return "default";
    }
}

struct Hit {
    NodeTag *tag = nullptr;
    wlr_surface *surface = nullptr;
    wlr_scene_buffer *buffer = nullptr; // the surface's scene buffer
    double sx = 0, sy = 0;
    Window *win = nullptr;
    FrameHit frame;
};

NodeTag *tagFor(wlr_scene_node *node) {
    while (node) {
        if (node->data)
            return static_cast<NodeTag *>(node->data);
        node = node->parent ? &node->parent->node : nullptr;
    }
    return nullptr;
}

// The toolbar gets the pointer only where it is the topmost thing on screen:
// a fullscreen window (AboveDock layer) covers it, and a game must then get
// the pointer at the bottom edge too (e.g. edge panning).
bool toolbarOnTop(Server &s, double lx, double ly) {
    if (!s.toolbar || !s.toolbar->contains(lx, ly))
        return false;
    double nx, ny;
    wlr_scene_node *node = s.inputNodeAt(lx, ly, &nx, &ny);
    NodeTag *t = tagFor(node);
    return t && t->kind == NodeTag::Toolbar;
}

// The invisible resize area around windows (session.screen0.resizeMargin,
// in init-wayland; default 10 logical pixels): over the desktop, close to a
// window's frame, the pointer acts like on the window's border. Thin
// borders (1 px in most styles) are hard to hit on high resolution screens.
bool marginHit(Server &s, double lx, double ly, Hit &h) {
    int m = s.config.scrInt("resizeMargin", 10);
    if (m <= 0)
        return false;
    for (Window *w : s.stackingOrder()) { // top first
        wlr_box fb = w->frameBox();
        if (w->fullscreen || w->isMaximized() || w->layer == Layer::Desktop)
            continue;
        if (lx < fb.x - m || lx >= fb.x + fb.width + m || ly < fb.y - m || ly >= fb.y + fb.height + m)
            continue;
        uint32_t e = 0;
        if (lx < fb.x)
            e |= WLR_EDGE_LEFT;
        else if (lx >= fb.x + fb.width)
            e |= WLR_EDGE_RIGHT;
        if (ly < fb.y)
            e |= WLR_EDGE_TOP;
        else if (ly >= fb.y + fb.height)
            e |= WLR_EDGE_BOTTOM;
        // near a corner along a side: that corner
        const int corner = std::max(20, w->frame->titleHeight);
        if (e == WLR_EDGE_LEFT || e == WLR_EDGE_RIGHT) {
            if (ly < fb.y + corner)
                e |= WLR_EDGE_TOP;
            else if (ly >= fb.y + fb.height - corner)
                e |= WLR_EDGE_BOTTOM;
        } else if (e == WLR_EDGE_TOP || e == WLR_EDGE_BOTTOM) {
            if (lx < fb.x + corner)
                e |= WLR_EDGE_LEFT;
            else if (lx >= fb.x + fb.width - corner)
                e |= WLR_EDGE_RIGHT;
        }
        h.win = w;
        h.tag = &w->tag;
        h.surface = nullptr;
        h.frame = FrameHit{};
        h.frame.part = FramePart::Border;
        h.frame.edges = e;
        return true;
    }
    return false;
}

// A layout position in the surface pixels of the scene buffer b, as
// wlr_scene_node_at gives them under the pointer: relative to where b is
// now, through its point_accepts_input (crops, X11 surfaces shown smaller or
// larger than their buffer). The position may be outside the surface.
void bufferLocal(wlr_scene_buffer *b, double lx, double ly, double *sx, double *sy) {
    int nx = 0, ny = 0;
    wlr_scene_node_coords(&b->node, &nx, &ny);
    *sx = lx - nx;
    *sy = ly - ny;
    if (b->point_accepts_input)
        b->point_accepts_input(b, sx, sy);
}

Hit hitTest(Server &s, double lx, double ly) {
    Hit h;
    double nx, ny;
    wlr_scene_node *node = s.inputNodeAt(lx, ly, &nx, &ny);
    if (!node) {
        marginHit(s, lx, ly, h);
        return h;
    }
    if (node->type == WLR_SCENE_NODE_BUFFER) {
        wlr_scene_buffer *b = wlr_scene_buffer_from_node(node);
        if (wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(b)) {
            h.surface = ss->surface;
            h.buffer = b;
            h.sx = nx;
            h.sy = ny;
        }
    }
    h.tag = tagFor(node);
    if (h.tag && h.tag->kind == NodeTag::Window) {
        h.win = static_cast<Window *>(h.tag->ptr);
        h.frame = h.win->frame->hit(lx - h.win->x, ly - h.win->y);
        // a client surface (or a popup reaching over the frame) wins over decorations
        if (h.surface)
            h.frame.part = FramePart::Client;
        return h;
    }
    // over the desktop (our background, or a wallpaper/desktop layer
    // surface): maybe the resize area of a nearby window
    // (untagged surfaces, e.g. drag and drop icons, are not the desktop)
    bool desktop = (!h.tag && !h.surface) || (h.tag && h.tag->kind == NodeTag::Background);
    if (h.tag && h.tag->kind == NodeTag::LayerSurface) {
        auto *ls = static_cast<LayerSurface *>(h.tag->ptr);
        desktop = ls->layer->current.layer <= ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM;
    }
    if (desktop) {
        Hit m;
        if (marginHit(s, lx, ly, m))
            return m;
    }
    return h;
}

std::vector<unsigned> contextsFor(const FrameHit &fh) {
    switch (fh.part) {
    case FramePart::Client: return {CTX_WINDOW};
    case FramePart::Titlebar: return {CTX_TITLEBAR, CTX_WINDOW};
    case FramePart::Label: return {CTX_TAB, CTX_TITLEBAR, CTX_WINDOW};
    case FramePart::Button: return {CTX_TITLEBAR, CTX_WINDOW};
    case FramePart::Handle:
    case FramePart::Border: return {CTX_WINDOWBORDER, CTX_WINDOW};
    case FramePart::LeftGrip: return {CTX_LEFTGRIP, CTX_WINDOWBORDER, CTX_WINDOW};
    case FramePart::RightGrip: return {CTX_RIGHTGRIP, CTX_WINDOWBORDER, CTX_WINDOW};
    default: return {CTX_WINDOW};
    }
}

// The ParsedCommand of the first StartResizing/StartMoving in a command
// (also inside MacroCmd), or nullptr.
const ParsedCommand *findDragCommand(const ParsedCommand &pc) {
    if (pc.name == "startresizing" || pc.name == "startmoving")
        return &pc;
    for (const auto &c : pc.children)
        if (const ParsedCommand *r = findDragCommand(c))
            return r;
    return nullptr;
}

// Edges a "Move1" drag starting at (lx, ly) on a frame part would resize,
// or 0 when it would move the window (or do nothing).
uint32_t dragResizeEdges(Server &s, Window *w, const FrameHit &fh, double lx, double ly, unsigned mods) {
    if (!s.keys || !(fh.part == FramePart::Border || fh.part == FramePart::Handle ||
                     fh.part == FramePart::LeftGrip || fh.part == FramePart::RightGrip))
        return 0;
    for (unsigned c : contextsFor(fh)) {
        std::string text = s.keys->findMouseText(KeyStep::MouseMove, 1, mods, c, false);
        if (text.empty())
            continue;
        auto pc = parseCommand(text);
        const ParsedCommand *drag = pc ? findDragCommand(*pc) : nullptr;
        if (!drag || drag->name != "startresizing")
            return 0;
        wlr_box fb = w->frameBox();
        return resizeEdgesFor(drag->args, static_cast<int>(lx) - fb.x, static_cast<int>(ly) - fb.y, fb.width,
                              fb.height, fh.edges);
    }
    return 0;
}

} // namespace

// --- setup ---------------------------------------------------------------------------------

void Server::initInput() {
    seat = wlr_seat_create(display, "seat0");
    cursor = wlr_cursor_create();
    wlr_cursor_attach_output_layout(cursor, outputLayout);
    const char *theme = getenv("XCURSOR_THEME");
    const char *size_s = getenv("XCURSOR_SIZE");
    int size = size_s ? std::max(8, atoi(size_s)) : 24;
    xcursorMgr = wlr_xcursor_manager_create(theme, size);
    wlr_xcursor_manager_load(xcursorMgr, 1);

    m_cursorMotion.connect(&cursor->events.motion, [this](void *d) {
        onCursorMotion(static_cast<wlr_pointer_motion_event *>(d));
    });
    m_cursorMotionAbs.connect(&cursor->events.motion_absolute, [this](void *d) {
        onCursorMotionAbsolute(static_cast<wlr_pointer_motion_absolute_event *>(d));
    });
    m_cursorButton.connect(&cursor->events.button, [this](void *d) {
        onCursorButton(static_cast<wlr_pointer_button_event *>(d));
    });
    m_cursorAxis.connect(&cursor->events.axis, [this](void *d) {
        onCursorAxis(static_cast<wlr_pointer_axis_event *>(d));
    });
    m_cursorFrame.connect(&cursor->events.frame, [this](void *) { onCursorFrame(); });

    m_newInput.connect(&backend->events.new_input,
                       [this](void *d) { onNewInput(static_cast<wlr_input_device *>(d)); });

    m_requestCursor.connect(&seat->events.request_set_cursor, [this](void *d) {
        auto *ev = static_cast<wlr_seat_pointer_request_set_cursor_event *>(d);
        // locked: the cursor is ours (Server::showLockedCursor), not the lock
        // screen's (swaylock hides it, the screen would look dead)
        if (grabActive() || locked)
            return;
        if (seat->pointer_state.focused_client != ev->seat_client)
            return;
        bool x11 = xwayland && xwayland->server && ev->seat_client->client == xwayland->server->client;
        if (x11 && std::abs(xScale - 1.0) > 0.01) {
            setX11Cursor(ev->surface, ev->hotspot_x, ev->hotspot_y);
            return;
        }
        dropX11Cursor();
        wlr_cursor_set_surface(cursor, ev->surface, ev->hotspot_x, ev->hotspot_y);
        cursorShows = ev->surface ? "client" : "none";
    });
    m_requestSetSelection.connect(&seat->events.request_set_selection, [this](void *d) {
        auto *ev = static_cast<wlr_seat_request_set_selection_event *>(d);
        wlr_seat_set_selection(seat, ev->source, ev->serial);
    });
    m_requestSetPrimary.connect(&seat->events.request_set_primary_selection, [this](void *d) {
        auto *ev = static_cast<wlr_seat_request_set_primary_selection_event *>(d);
        wlr_seat_set_primary_selection(seat, ev->source, ev->serial);
    });
    m_requestStartDrag.connect(&seat->events.request_start_drag, [this](void *d) {
        auto *ev = static_cast<wlr_seat_request_start_drag_event *>(d);
        if (wlr_seat_validate_pointer_grab_serial(seat, ev->origin, ev->serial))
            wlr_seat_start_pointer_drag(seat, ev->drag, ev->serial);
        else
            wlr_data_source_destroy(ev->drag->source);
    });
    m_startDrag.connect(&seat->events.start_drag, [this](void *d) {
        auto *drag = static_cast<wlr_drag *>(d);
        if (drag->icon) {
            // in the scene while the drag goes on; afterwards the surface is
            // outside it (see the new_surface watch in Server::init)
            struct IconWatch {
                Server *s;
                wlr_surface *surface;
                Listener destroy;
            };
            auto *iw = new IconWatch{this, drag->icon->surface, {}};
            m_dragIconSurfaces.insert(iw->surface);
            iw->destroy.connect(&drag->icon->events.destroy, [iw](void *) {
                iw->s->m_dragIconSurfaces.erase(iw->surface);
                delete iw;
            });
            wlr_scene_tree *t = wlr_scene_drag_icon_create(dragTree, drag->icon);
            drag->icon->data = t;
            wlr_scene_node_set_position(&dragTree->node, static_cast<int>(cursor->x),
                                        static_cast<int>(cursor->y));
        }
    });
}

void Server::onNewInput(wlr_input_device *dev) {
    switch (dev->type) {
    case WLR_INPUT_DEVICE_KEYBOARD: {
        wlr_keyboard *wk = wlr_keyboard_from_input_device(dev);
        auto kb = std::make_unique<Keyboard>(*this, wk);
        // virtual keyboards (input tools, remote desktops) must send their
        // own keymap before any key (virtual-keyboard-v1), and it replaces
        // whatever we set: only the repeat settings for them
        kb->isVirtual = wlr_input_device_get_virtual_keyboard(dev) != nullptr;
        if (kb->isVirtual)
            kb->layout = "its own keymap";
        applyKeyboardSettings(kb.get(), !kb->isVirtual);
        Keyboard *k = kb.get();
        k->modifiers.connect(&wk->events.modifiers, [this, k](void *) {
            // the layout switched on this keyboard (an XKB option like
            // grp:alt_shift_toggle): on all of them, the toolbar, the window
            if (!k->isVirtual && !m_keymapChanging && k->kb->keymap && k->kb->modifiers.group != keyboardLayout)
                setKeyboardLayout(k->kb->modifiers.group);
            wlr_seat_set_keyboard(seat, k->kb);
            wlr_seat_keyboard_notify_modifiers(seat, &k->kb->modifiers);
            unsigned mods = wlr_keyboard_get_modifiers(k->kb) & ~MOD_IGNORE;
            if (m_cycling && mods == 0)
                endCycling();
        });
        k->key.connect(&wk->events.key, [this, k](void *d) {
            auto *ev = static_cast<wlr_keyboard_key_event *>(d);
            wlr_idle_notifier_v1_notify_activity(idleNotifier, seat);
            if (screenIdle)
                screenIdle->activity();
            if (!onKey(k, ev)) {
                wlr_seat_set_keyboard(seat, k->kb);
                wlr_seat_keyboard_notify_key(seat, ev->time_msec, ev->keycode, ev->state);
            }
        });
        k->destroy.connect(&dev->events.destroy, [this, k](void *) {
            keyboards.remove_if([k](const std::unique_ptr<Keyboard> &p) { return p.get() == k; });
            updateCapabilities();
        });
        wlr_seat_set_keyboard(seat, wk);
        keyboards.push_back(std::move(kb));
        // one plugged in: the layout the others have
        if (!k->isVirtual)
            setKeyboardLayout(keyboardLayout);
        break;
    }
    case WLR_INPUT_DEVICE_POINTER: {
        auto p = std::make_unique<Pointer>();
        p->dev = dev;
        Pointer *pp = p.get();
        p->destroy.connect(&dev->events.destroy, [this, pp](void *) {
            pointers.remove_if([pp](const std::unique_ptr<Pointer> &q) { return q.get() == pp; });
        });
        pointers.push_back(std::move(p));
        applyPointerSettings(pp);
        wlr_cursor_attach_input_device(cursor, dev);
        break;
    }
    default:
        break;
    }
    updateCapabilities();
}

void Server::applyKeyboardSettings(Keyboard *k, bool keymap) {
    auto cfg = [this](const std::string &n) { return config.str(n); };
    auto env = [](const char *n) -> const char * { return getenv(n); };
    KeyboardSettings ks = resolveKeyboard(cfg, env, systemKeyboardConfig());
    wlr_keyboard_set_repeat_info(k->kb, ks.repeatRate, ks.repeatDelay);
    if (!keymap)
        return;
    xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    xkb_keymap *km = nullptr;
    std::string desc;
    if (!ks.keymapFile.empty()) {
        // a whole keymap (xkbcomp's format), e.g. what xmodmap was for
        std::string path = expandPath(ks.keymapFile);
        if (FILE *f = fopen(path.c_str(), "r")) {
            km = xkb_keymap_new_from_file(ctx, f, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
            fclose(f);
        }
        if (km)
            desc = "keymapFile " + path;
        else
            wlr_log(WLR_ERROR, "session.keyboard.keymapFile %s could not be read or compiled, using the layout",
                    path.c_str());
    }
    if (!km) {
        xkb_rule_names names{};
        names.model = ks.xkb.model.empty() ? nullptr : ks.xkb.model.c_str();
        names.layout = ks.xkb.layout.empty() ? nullptr : ks.xkb.layout.c_str();
        names.variant = ks.xkb.variant.empty() ? nullptr : ks.xkb.variant.c_str();
        names.options = ks.xkb.options.empty() ? nullptr : ks.xkb.options.c_str();
        km = xkb_keymap_new_from_names(ctx, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
        desc = (ks.xkb.layout.empty() ? std::string("us (default)") : ks.xkb.layout) +
               (ks.xkb.variant.empty() ? "" : "(" + ks.xkb.variant + ")") +
               (ks.xkb.options.empty() ? "" : " options " + ks.xkb.options) + " from " + ks.source;
        if (!km) {
            wlr_log(WLR_ERROR, "keyboard layout '%s' (model '%s', variant '%s', options '%s') failed, using the default",
                    ks.xkb.layout.c_str(), ks.xkb.model.c_str(), ks.xkb.variant.c_str(), ks.xkb.options.c_str());
            // a fixed one: "the defaults" would come from XKB_DEFAULT_* again
            xkb_rule_names us{};
            us.layout = "us";
            km = xkb_keymap_new_from_names(ctx, &us, XKB_KEYMAP_COMPILE_NO_FLAGS);
            desc = "us (default: the layout failed)";
        }
    }
    if (km) {
        // a new keymap starts with its first layout: that is no switch
        m_keymapChanging = true;
        wlr_keyboard_set_keymap(k->kb, km);
        m_keymapChanging = false;
        xkb_keymap_unref(km);
        k->layout = desc;
        wlr_log(WLR_INFO, "keyboard %s: layout %s, repeat %d/s after %d ms", k->kb->base.name ? k->kb->base.name : "",
                desc.c_str(), ks.repeatRate, ks.repeatDelay);
    }
    xkb_context_unref(ctx);
}

void Server::applyPointerSettings(Pointer *p) {
    if (!wlr_input_device_is_libinput(p->dev)) {
        p->applied = "not libinput";
        return;
    }
    libinput_device *li = wlr_libinput_get_device_handle(p->dev);
    bool touchpad = libinput_device_config_tap_get_finger_count(li) > 0;
    auto cfg = [this](const std::string &n) { return config.str(n); };
    auto env = [](const char *n) -> const char * { return getenv(n); };
    PointerSettings ps = resolvePointer(cfg, env, touchpad);
    std::string a = touchpad ? "touchpad" : "pointer";
    // what is not set goes back to the device's default (a setting removed)
    if (libinput_device_config_accel_is_available(li)) {
        double sp = ps.accelSpeed ? *ps.accelSpeed : libinput_device_config_accel_get_default_speed(li);
        libinput_device_config_accel_set_speed(li, sp);
        uint32_t profiles = libinput_device_config_accel_get_profiles(li);
        libinput_config_accel_profile prof = libinput_device_config_accel_get_default_profile(li);
        if (ps.flatAccel)
            prof = *ps.flatAccel ? LIBINPUT_CONFIG_ACCEL_PROFILE_FLAT : LIBINPUT_CONFIG_ACCEL_PROFILE_ADAPTIVE;
        if (profiles & prof)
            libinput_device_config_accel_set_profile(li, prof);
        char buf[64];
        snprintf(buf, sizeof buf, " speed %.2f %s", sp, prof == LIBINPUT_CONFIG_ACCEL_PROFILE_FLAT ? "flat" : "adaptive");
        a += buf;
    }
    if (libinput_device_config_scroll_has_natural_scroll(li)) {
        bool on = ps.naturalScroll ? *ps.naturalScroll : libinput_device_config_scroll_get_default_natural_scroll_enabled(li);
        libinput_device_config_scroll_set_natural_scroll_enabled(li, on);
        a += on ? " natural-scroll" : "";
    }
    if (libinput_device_config_left_handed_is_available(li)) {
        bool on = ps.leftHanded ? *ps.leftHanded : libinput_device_config_left_handed_get_default(li);
        libinput_device_config_left_handed_set(li, on);
        a += on ? " left-handed" : "";
    }
    if (touchpad) {
        bool tap = ps.tap.value_or(true);
        libinput_device_config_tap_set_enabled(li, tap ? LIBINPUT_CONFIG_TAP_ENABLED : LIBINPUT_CONFIG_TAP_DISABLED);
        a += tap ? " tap" : "";
        if (libinput_device_config_dwt_is_available(li)) {
            bool dwt = ps.disableWhileTyping.value_or(true);
            libinput_device_config_dwt_set_enabled(li, dwt ? LIBINPUT_CONFIG_DWT_ENABLED : LIBINPUT_CONFIG_DWT_DISABLED);
            a += dwt ? " disable-while-typing" : "";
        }
        uint32_t methods = libinput_device_config_click_get_methods(li);
        libinput_config_click_method m = libinput_device_config_click_get_default_method(li);
        if (ps.clickFinger)
            m = *ps.clickFinger ? LIBINPUT_CONFIG_CLICK_METHOD_CLICKFINGER : LIBINPUT_CONFIG_CLICK_METHOD_BUTTON_AREAS;
        if (methods & m)
            libinput_device_config_click_set_method(li, m);
    }
    p->applied = a;
    wlr_log(WLR_INFO, "%s %s:%s", touchpad ? "touchpad" : "pointer", p->dev->name ? p->dev->name : "",
            a.substr(a.find(' ') == std::string::npos ? a.size() : a.find(' ')).c_str());
}

void Server::applyInputSettings() {
    for (auto &k : keyboards)
        applyKeyboardSettings(k.get(), !k->isVirtual);
    for (auto &p : pointers)
        applyPointerSettings(p.get());
    // the keymaps are new: the layout that was active (if there still is one)
    setKeyboardLayout(keyboardLayout);
}

uint32_t Server::keyboardLayoutCount() const {
    for (const auto &k : keyboards)
        if (!k->isVirtual && k->kb->keymap)
            return std::max<uint32_t>(1, xkb_keymap_num_layouts(k->kb->keymap));
    // no keyboard (yet): from the setting
    auto cfg = [this](const std::string &n) { return config.str(n); };
    auto env = [](const char *n) -> const char * { return getenv(n); };
    KeyboardSettings ks = resolveKeyboard(cfg, env, systemKeyboardConfig());
    return std::max<size_t>(1, split(ks.xkb.layout, ',', false).size());
}

std::string Server::keyboardLayoutName(uint32_t index) const {
    auto cfg = [this](const std::string &n) { return config.str(n); };
    auto env = [](const char *n) -> const char * { return getenv(n); };
    KeyboardSettings ks = resolveKeyboard(cfg, env, systemKeyboardConfig());
    std::string fallback;
    for (const auto &k : keyboards)
        if (!k->isVirtual && k->kb->keymap && index < xkb_keymap_num_layouts(k->kb->keymap)) {
            const char *n = xkb_keymap_layout_get_name(k->kb->keymap, index);
            fallback = n ? n : "";
            break;
        }
    if (fallback.empty())
        fallback = ks.xkb.layout.empty() ? std::string("us") : std::to_string(index + 1);
    // a keymapFile: its own names (the rule names are not what it has)
    if (!ks.keymapFile.empty())
        return fallback;
    return layoutShortName(ks.xkb.layout.empty() ? std::string("us") : ks.xkb.layout, ks.xkb.variant, index, fallback);
}

std::string Server::keyboardLayoutLongName(uint32_t index) const {
    for (const auto &k : keyboards)
        if (!k->isVirtual && k->kb->keymap && index < xkb_keymap_num_layouts(k->kb->keymap)) {
            const char *n = xkb_keymap_layout_get_name(k->kb->keymap, index);
            if (n && *n)
                return n;
            break;
        }
    return keyboardLayoutName(index);
}

void Server::setKeyboardLayout(uint32_t index) {
    uint32_t n = keyboardLayoutCount();
    if (index >= n)
        index = 0;
    bool changed = index != keyboardLayout;
    keyboardLayout = index;
    // every keyboard of the seat, the one in use last (the seat stays on it)
    wlr_keyboard *current = wlr_seat_get_keyboard(seat);
    auto apply = [index](wlr_keyboard *kb) {
        if (kb->keymap && kb->modifiers.group != index && index < xkb_keymap_num_layouts(kb->keymap))
            wlr_keyboard_notify_modifiers(kb, kb->modifiers.depressed, kb->modifiers.latched, kb->modifiers.locked,
                                          index);
    };
    for (auto &k : keyboards)
        if (!k->isVirtual && k->kb != current)
            apply(k->kb);
    for (auto &k : keyboards)
        if (!k->isVirtual && k->kb == current)
            apply(k->kb);
    if (focused && config.boolean("session.keyboard.layoutPerWindow", false))
        focused->keyboardLayout = static_cast<int>(index);
    if (changed) {
        wlr_log(WLR_INFO, "keyboard layout %u: %s", index + 1, keyboardLayoutName(index).c_str());
        if (toolbar)
            toolbar->update();
    }
}

void Server::addKeyboardLayout(const std::string &code, const std::string &variant) {
    auto cfg = [this](const std::string &n) { return config.str(n); };
    auto env = [](const char *n) -> const char * { return getenv(n); };
    KeyboardSettings ks = resolveKeyboard(cfg, env, systemKeyboardConfig());
    std::string layouts = ks.xkb.layout.empty() ? std::string("us") : ks.xkb.layout, variants = ks.xkb.variant;
    if (split(layouts, ',', false).size() >= kMaxKeyboardLayouts)
        return;
    ::fbwl::addKeyboardLayout(layouts, variants, code, variant);
    if (!config.setWayland("session.keyboard.layout", layouts) ||
        !config.setWayland("session.keyboard.variant", variants))
        wlr_log(WLR_ERROR, "could not write %s", config.waylandPath().c_str());
    wlr_log(WLR_INFO, "keyboard layouts: %s (variants %s)", layouts.c_str(), variants.c_str());
    applyInputSettings(); // the keymaps with it; the active layout stays
    if (toolbar)
        toolbar->update();
}

void Server::removeKeyboardLayout(uint32_t index) {
    auto cfg = [this](const std::string &n) { return config.str(n); };
    auto env = [](const char *n) -> const char * { return getenv(n); };
    KeyboardSettings ks = resolveKeyboard(cfg, env, systemKeyboardConfig());
    std::string layouts = ks.xkb.layout, variants = ks.xkb.variant;
    size_t n = split(layouts, ',', false).size();
    if (n < 2 || index >= n)
        return; // the last one stays
    ::fbwl::removeKeyboardLayout(layouts, variants, index);
    if (!config.setWayland("session.keyboard.layout", layouts) ||
        !config.setWayland("session.keyboard.variant", variants))
        wlr_log(WLR_ERROR, "could not write %s", config.waylandPath().c_str());
    wlr_log(WLR_INFO, "keyboard layouts: %s (variants %s)", layouts.c_str(), variants.c_str());
    // the active one and the windows' own ones move with the list
    auto shift = [index](uint32_t i) -> uint32_t { return i == index ? 0 : i > index ? i - 1 : i; };
    keyboardLayout = shift(keyboardLayout);
    for (Window *w : windows)
        if (w->keyboardLayout >= 0)
            w->keyboardLayout = static_cast<int>(shift(static_cast<uint32_t>(w->keyboardLayout)));
    applyInputSettings();
    if (toolbar)
        toolbar->update();
}

void Server::keyboardLayoutFocused(Window *w) {
    if (!w || !config.boolean("session.keyboard.layoutPerWindow", false))
        return;
    // a new window: the layout it opened with; later its own again
    if (w->keyboardLayout < 0)
        w->keyboardLayout = static_cast<int>(keyboardLayout);
    else if (static_cast<uint32_t>(w->keyboardLayout) != keyboardLayout)
        setKeyboardLayout(static_cast<uint32_t>(w->keyboardLayout));
}

std::string Server::describeInput() const {
    std::string o;
    auto cfg = [this](const std::string &n) { return config.str(n); };
    auto env = [](const char *n) -> const char * { return getenv(n); };
    KeyboardSettings ks = resolveKeyboard(cfg, env, systemKeyboardConfig());
    o += "settings\tlayout=" + ks.xkb.layout + "\tvariant=" + ks.xkb.variant + "\tmodel=" + ks.xkb.model +
         "\toptions=" + ks.xkb.options + "\tsource=" + ks.source + "\tkeymapFile=" + ks.keymapFile +
         "\trate=" + std::to_string(ks.repeatRate) + "\tdelay=" + std::to_string(ks.repeatDelay) + "\n";
    o += "layout\tindex=" + std::to_string(keyboardLayout + 1) + "\tname=" + keyboardLayoutName(keyboardLayout) +
         "\tcount=" + std::to_string(keyboardLayoutCount()) + "\n";
    for (const auto &k : keyboards)
        o += std::string("keyboard\tname=") + (k->kb->base.name ? k->kb->base.name : "") +
             "\tvirtual=" + (k->isVirtual ? "1" : "0") + "\tlayout=" + k->layout +
             "\tgroup=" + std::to_string(k->kb->modifiers.group) +
             "\trate=" + std::to_string(k->kb->repeat_info.rate) +
             "\tdelay=" + std::to_string(k->kb->repeat_info.delay) + "\n";
    for (const auto &p : pointers)
        o += std::string("pointer\tname=") + (p->dev->name ? p->dev->name : "") + "\t" + p->applied + "\n";
    return o;
}

void Server::updateCapabilities() {
    uint32_t caps = WL_SEAT_CAPABILITY_POINTER;
    if (!keyboards.empty())
        caps |= WL_SEAT_CAPABILITY_KEYBOARD;
    wlr_seat_set_capabilities(seat, caps);
}

unsigned Server::currentModifiers() const {
    wlr_keyboard *kb = wlr_seat_get_keyboard(seat);
    return kb ? (wlr_keyboard_get_modifiers(kb) & ~MOD_IGNORE) : 0;
}

void Server::cancelKeyChain() {
    if (keys)
        keys->resetChain();
}

void Server::setKeyMode(const std::string &mode) {
    if (keys)
        keys->setMode(mode);
}

// --- keyboard ------------------------------------------------------------------------------

bool Server::onKey(Keyboard *k, wlr_keyboard_key_event *ev) {
    uint32_t xkeycode = ev->keycode + 8;
    bool pressed = ev->state == WL_KEYBOARD_KEY_STATE_PRESSED;
    if (pressed) {
        m_lastKeyPressMs = nowMsec();
        m_typed = true;
    }
    xkb_state *state = k->kb->xkb_state;

    // VT switching always works
    const xkb_keysym_t *tsyms;
    int nt = xkb_state_key_get_syms(state, xkeycode, &tsyms);
    if (pressed && session) {
        for (int i = 0; i < nt; ++i) {
            if (tsyms[i] >= XKB_KEY_XF86Switch_VT_1 && tsyms[i] <= XKB_KEY_XF86Switch_VT_12) {
                wlr_session_change_vt(session, tsyms[i] - XKB_KEY_XF86Switch_VT_1 + 1);
                return true;
            }
        }
    }
    if (locked) {
        // locked without a lock screen (it crashed): a key starts a new one
        if (pressed && !lockerRunning())
            lockScreen("a key while no lock screen runs");
        return false;
    }

    // released keys whose press we consumed are swallowed too; an open
    // text dialog is told first (it repeats a held key itself and stops on
    // the release, and the press of every key it got was consumed)
    if (!pressed && xkeycode == m_bindingRepeat.keycode)
        stopBindingRepeat();
    if (pressed && m_bindingRepeat.keycode && xkeycode != m_bindingRepeat.keycode)
        stopBindingRepeat(); // another key
    if (!pressed) {
        if (dialog)
            dialog->keyReleased(xkeycode);
        auto it = std::find(m_consumedKeys.begin(), m_consumedKeys.end(), xkeycode);
        if (it != m_consumedKeys.end()) {
            m_consumedKeys.erase(it);
            return true;
        }
    }

    // fluxbox matches the unshifted keysym (level 0) plus modifiers
    xkb_layout_index_t layout = xkb_state_key_get_layout(state, xkeycode);
    const xkb_keysym_t *syms;
    int n = xkb_keymap_key_get_syms_by_level(k->kb->keymap, xkeycode, layout, 0, &syms);
    uint32_t sym = n > 0 ? xkb_keysym_to_lower(syms[0]) : 0;
    unsigned mods = wlr_keyboard_get_modifiers(k->kb);

    // while a binding (or grab) handles this press, a focus change it makes
    // must not report this key as held to the new focus (setKeyboardFocus)
    struct PressGuard {
        uint32_t &slot;
        PressGuard(uint32_t &s, uint32_t k) : slot(s) { slot = k; }
        ~PressGuard() { slot = 0; }
    } guard(m_keyInBinding, pressed ? xkeycode : 0);

    // a text dialog has the keyboard: the key's symbol and the text it types
    if (dialog) {
        if (pressed) {
            char buf[64] = {};
            int n = xkb_state_key_get_utf8(state, xkeycode, buf, sizeof buf);
            std::string text = n > 0 ? std::string(buf, std::min<int>(n, sizeof buf - 1)) : std::string();
            m_consumedKeys.push_back(xkeycode);
            uint32_t dsym = nt > 0 ? tsyms[0] : sym;
            // dead keys (~ on a Swedish keyboard: AltGr+¨ then Space) and
            // Compose sequences, as clients do it
            if (dialog->compose(dsym, text))
                dialog->keyPressed(xkeycode, dsym, mods, text);
            return true;
        }
    }

    if (keyboardGrab) {
        uint32_t tsym = nt > 0 ? tsyms[0] : sym;
        if (pressed) {
            auto grab = keyboardGrab; // the grab may remove itself
            if (grab(tsym, mods, true)) {
                m_consumedKeys.push_back(xkeycode);
                return true;
            }
        }
    }

    if (!pressed || !keys)
        return false;

    // a client may inhibit compositor shortcuts (e.g. a VM viewer)
    if (shortcutsInhibit && seat->keyboard_state.focused_surface) {
        wlr_keyboard_shortcuts_inhibitor_v1 *inh;
        wl_list_for_each(inh, &shortcutsInhibit->inhibitors, link) {
            if (inh->surface == seat->keyboard_state.focused_surface && inh->active)
                return false;
        }
    }

    CmdContext ctx;
    ctx.fromKeyboard = true;
    ctx.win = focused;
    ctx.x = cursor->x;
    ctx.y = cursor->y;
    Command *ran = nullptr;
    if (keys->handleKey(sym, xkeycode, mods, ctx, &ran)) {
        m_consumedKeys.push_back(xkeycode);
        if (ran && ran->repeatable())
            startBindingRepeat(k, xkeycode, ran);
        return true;
    }
    return false;
}

void Server::startBindingRepeat(Keyboard *k, uint32_t keycode, Command *cmd) {
    m_bindingRepeat.keycode = keycode;
    m_bindingRepeat.cmd = cmd;
    m_bindingRepeat.rate = k->kb->repeat_info.rate;
    m_bindingRepeat.delay = k->kb->repeat_info.delay;
    if (m_bindingRepeat.rate <= 0) {
        stopBindingRepeat(); // the keyboard does not repeat
        return;
    }
    if (!m_bindingRepeat.timer)
        m_bindingRepeat.timer = wl_event_loop_add_timer(loop, [](void *d) -> int {
            auto *s = static_cast<Server *>(d);
            BindingRepeat &r = s->m_bindingRepeat;
            if (!r.cmd)
                return 0;
            CmdContext ctx;
            ctx.fromKeyboard = true;
            ctx.win = s->focused;
            ctx.x = s->cursor->x;
            ctx.y = s->cursor->y;
            r.cmd->execute(*s, ctx);
            if (r.cmd) // still held
                wl_event_source_timer_update(r.timer, std::max(1, 1000 / r.rate));
            return 0;
        }, this);
    wl_event_source_timer_update(m_bindingRepeat.timer, std::max(1, m_bindingRepeat.delay));
}

void Server::stopBindingRepeat() {
    m_bindingRepeat.keycode = 0;
    m_bindingRepeat.cmd = nullptr;
    if (m_bindingRepeat.timer)
        wl_event_source_timer_update(m_bindingRepeat.timer, 0);
}

// --- pointer ----------------------------------------------------------------------------------

void Server::onCursorMotion(wlr_pointer_motion_event *ev) {
    wlr_idle_notifier_v1_notify_activity(idleNotifier, seat);
    if (screenIdle)
        screenIdle->activity();
    wlr_relative_pointer_manager_v1_send_relative_motion(relativePointer, seat, uint64_t(ev->time_msec) * 1000,
                                                         ev->delta_x, ev->delta_y, ev->unaccel_dx, ev->unaccel_dy);
    // locked pointer constraint: do not move the cursor
    if (wlr_surface *s = seat->pointer_state.focused_surface) {
        wlr_pointer_constraint_v1 *c = wlr_pointer_constraints_v1_constraint_for_surface(pointerConstraints, s, seat);
        if (c && c->type == WLR_POINTER_CONSTRAINT_V1_LOCKED && !grabActive())
            return;
    }
    wlr_cursor_move(cursor, &ev->pointer->base, ev->delta_x, ev->delta_y);
    processCursorMotion(ev->time_msec);
}

void Server::onCursorMotionAbsolute(wlr_pointer_motion_absolute_event *ev) {
    wlr_idle_notifier_v1_notify_activity(idleNotifier, seat);
    if (screenIdle)
        screenIdle->activity();
    wlr_cursor_warp_absolute(cursor, &ev->pointer->base, ev->x, ev->y);
    processCursorMotion(ev->time_msec);
}

void Server::onCursorFrame() { wlr_seat_pointer_notify_frame(seat); }

void Server::pointerFocusUpdate() {
    if (!cursor || grabActive())
        return;
    processCursorMotion(nowMsec(), false);
}

// a tooltip for what is under the pointer: a cut off iconbar button (the
// toolbar on top there) or tab; nothing while a grab or a menu has it
static void updateTooltip(Server &s, const Hit &h, double cx, double cy) {
    if (!s.tooltip)
        return;
    const void *key = nullptr;
    int kind = 0;
    std::string text;
    if (!s.locked) {
        if (s.toolbar && (toolbarOnTop(s, cx, cy) || (h.tag && h.tag->kind == NodeTag::Toolbar))) {
            if (s.toolbar->tooltipAt(cx, cy, key, text))
                kind = 1;
        } else if (h.win && !h.surface && h.win->frame && h.frame.part == FramePart::Label && h.frame.tab >= 0 &&
                   h.frame.tab < static_cast<int>(h.win->frame->tabs.size())) {
            const Frame::TabPos &tp = h.win->frame->tabs[h.frame.tab];
            if (tp.cut) {
                key = h.frame.tab < static_cast<int>(h.win->clients.size())
                          ? static_cast<const void *>(h.win->clients[h.frame.tab])
                          : h.win;
                kind = 2;
                text = tp.text;
            }
        }
    }
    s.tooltip->hover(key, kind, text);
}

void Server::refreshTooltipSoon() {
    if (!tooltip || m_tooltipIdle)
        return;
    m_tooltipIdle = wl_event_loop_add_idle(loop, [](void *d) {
        auto *s = static_cast<Server *>(d);
        s->m_tooltipIdle = nullptr;
        if (s->m_grab.mode == Grab::None && !s->openMenu())
            updateTooltip(*s, hitTest(*s, s->cursor->x, s->cursor->y), s->cursor->x, s->cursor->y);
    }, this);
}

void Server::setGrabBuffer(wlr_scene_buffer *b) {
    m_grabBuffer = b;
    m_grabBufferDestroy.disconnect();
    if (b)
        m_grabBufferDestroy.connect(&b->node.events.destroy, [this](void *) {
            m_grabBuffer = nullptr;
            m_grabBufferDestroy.disconnect();
        });
}

void Server::processCursorMotion(uint32_t time, bool from_device) {
    double cx = cursor->x, cy = cursor->y;
    // no tooltip unless the end of this sets one (grabs, menus, dialogs return early)
    struct TooltipOff {
        Server &s;
        bool keep = false;
        ~TooltipOff() {
            if (!keep && s.tooltip)
                s.tooltip->hover(nullptr, 0, {});
        }
    } tipOff{*this};
    if (dragTree)
        wlr_scene_node_set_position(&dragTree->node, static_cast<int>(cx), static_cast<int>(cy));
    if (locked) {
        // only a lock surface gets the pointer. The cursor shows while the
        // mouse moves, so the screen is seen to be alive, and goes a moment
        // after (an OLED is not to keep it lit); not on its own (locking, a
        // lock surface shown), and not as the lock screen asks
        if (from_device)
            showLockedCursor();
        else if (!m_lockCursorShown)
            hideCursor();
        double sx = 0, sy = 0;
        wlr_surface *surface = nullptr;
        wlr_scene_node *node = inputNodeAt(cx, cy, &sx, &sy);
        if (node && node->type == WLR_SCENE_NODE_BUFFER)
            if (wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(wlr_scene_buffer_from_node(node)))
                if (wlr_session_lock_surface_v1_try_from_wlr_surface(wlr_surface_get_root_surface(ss->surface)))
                    surface = ss->surface;
        if (surface) {
            if (seat->pointer_state.focused_surface != surface)
                wlr_seat_pointer_notify_enter(seat, surface, sx, sy);
            wlr_seat_pointer_notify_motion(seat, time, sx, sy);
        } else {
            wlr_seat_pointer_notify_clear_focus(seat);
        }
        m_pointerFocusSurface = surface;
        return;
    }
    if (dialog && dialog->moving()) {
        dialog->moveTo(cx, cy);
        return;
    }

    switch (m_grab.mode) {
    case Grab::Move: {
        Window *w = m_grab.win;
        int nx = m_grab.winX + static_cast<int>(std::lround(cx - m_grab.startX));
        int ny = m_grab.winY + static_cast<int>(std::lround(cy - m_grab.startY));
        // edge snapping (session.screen0.edgeSnapThreshold)
        int snap = config.scrInt("edgeSnapThreshold", 10);
        if (snap > 0) {
            int fw = w->frameWidth(), fh = w->frameHeight();
            int bx = nx, by = ny, best_dx = snap + 1, best_dy = snap + 1;
            auto tryX = [&](int edge, int target) {
                int d = target - edge;
                if (std::abs(d) < std::abs(best_dx)) {
                    best_dx = d;
                }
            };
            auto tryY = [&](int edge, int target) {
                int d = target - edge;
                if (std::abs(d) < std::abs(best_dy))
                    best_dy = d;
            };
            for (Output *o : outputs) {
                wlr_box a = usableArea(o);
                tryX(bx, a.x);
                tryX(bx + fw, a.x + a.width);
                tryY(by, a.y);
                tryY(by + fh, a.y + a.height);
            }
            for (Window *o : windows) {
                if (o == w || !o->isVisible())
                    continue;
                wlr_box b = o->frameBox();
                if (by < b.y + b.height && by + fh > b.y) {
                    tryX(bx, b.x + b.width);
                    tryX(bx + fw, b.x);
                }
                if (bx < b.x + b.width && bx + fw > b.x) {
                    tryY(by, b.y + b.height);
                    tryY(by + fh, b.y);
                }
            }
            if (std::abs(best_dx) <= snap)
                nx += best_dx;
            if (std::abs(best_dy) <= snap)
                ny += best_dy;
        }
        // workspace warping when dragging past the left/right screen edge
        if (config.scrBool("workspacewarping", true) && from_device && workspaceCount > 1) {
            wlr_box lb;
            wlr_output_layout_get_box(outputLayout, nullptr, &lb);
            int dir = cx <= lb.x ? -1 : cx >= lb.x + lb.width - 1 ? 1 : 0;
            if (dir != 0) {
                int ws = ((currentWorkspace + dir) % workspaceCount + workspaceCount) % workspaceCount;
                double wx = dir < 0 ? lb.x + lb.width - 2 : lb.x + 1;
                setWorkspace(ws);
                wlr_cursor_warp(cursor, nullptr, wx, cy);
                // the window jumps with the pointer to the other edge (it
                // stayed at the edge it was dragged across and went off the
                // screen on the new workspace as the drag went on)
                nx = m_grab.winX + static_cast<int>(std::lround(cursor->x - m_grab.startX));
            }
        }
        w->move(nx, ny);
        return;
    }
    case Grab::Resize: {
        Window *w = m_grab.win;
        int dx = static_cast<int>(std::lround(cx - m_grab.startX));
        int dy = static_cast<int>(std::lround(cy - m_grab.startY));
        int fx = m_grab.winX, fy = m_grab.winY;
        int fw = w->frame->left + m_grab.winW + w->frame->right;
        int fh = w->frame->top + m_grab.winH + w->frame->bottom;
        int right = fx + fw, bottom = fy + fh;
        if (m_grab.edges & WLR_EDGE_LEFT)
            fx += dx;
        else if (m_grab.edges & WLR_EDGE_RIGHT)
            right += dx;
        if (m_grab.edges & WLR_EDGE_TOP)
            fy += dy;
        else if (m_grab.edges & WLR_EDGE_BOTTOM)
            bottom += dy;
        int nw = right - fx - w->frame->left - w->frame->right;
        int nh = bottom - fy - w->frame->top - w->frame->bottom;
        w->applySizeHints(nw, nh);
        if (m_grab.edges & WLR_EDGE_LEFT)
            fx = right - (w->frame->left + nw + w->frame->right);
        if (m_grab.edges & WLR_EDGE_TOP)
            fy = bottom - (w->frame->top + nh + w->frame->bottom);
        w->resizeAnchorX = right;
        w->resizeAnchorY = bottom;
        // apply it once per output frame: a gaming mouse moves at 1000 Hz
        // and more, every resize redraws the decorations and the client
        m_grab.pendX = fx;
        m_grab.pendY = fy;
        m_grab.pendW = nw;
        m_grab.pendH = nh;
        if (!m_grab.resizePending) {
            m_grab.resizePending = true;
            for (Output *o : outputs)
                wlr_output_schedule_frame(o->wlr);
        }
        return;
    }
    case Grab::Tabbing:
        setCursorImage("dnd-move");
        showTabDrag(cx, cy);
        return;
    case Grab::Pending: {
        double ddx = cx - m_grab.startX, ddy = cy - m_grab.startY;
        if (!m_grab.moved && ddx * ddx + ddy * ddy >= 9) {
            m_grab.moved = true;
            FBWL_TRACE(Focus, "focus: the pointer moved %.0f,%.0f since the press (%.0f,%.0f)", ddx, ddy, m_grab.startX,
                       m_grab.startY);
            // Move<N> bindings fire once the pointer moved with the button held
            Window *w = m_grab.win;
            if (w && std::find(windows.begin(), windows.end(), w) == windows.end())
                w = nullptr;
            CmdContext ctx;
            ctx.win = w;
            ctx.client = m_grab.client;
            ctx.fromMouse = true;
            ctx.button = m_grab.button;
            ctx.x = m_grab.startX;
            ctx.y = m_grab.startY;
            ctx.edges = m_grab.edges;
            Command *cmd = nullptr;
            unsigned ctx_mask = m_grab.context;
            std::vector<unsigned> order;
            for (unsigned bit : {CTX_TAB, CTX_TITLEBAR, CTX_LEFTGRIP, CTX_RIGHTGRIP, CTX_WINDOWBORDER,
                                 CTX_WINDOW, CTX_DESKTOP, CTX_TOOLBAR, CTX_ICONBUTTON})
                if (ctx_mask & bit)
                    order.push_back(bit);
            for (unsigned c : order) {
                ctx.context = c;
                if ((cmd = keys->findMouse(KeyStep::MouseMove, m_grab.button, m_grab.mods, c, false)))
                    break;
            }
            if (cmd) {
                double sx = m_grab.startX, sy = m_grab.startY;
                cmd->execute(*this, ctx);
                // grabs started by the command anchor at the press position
                if (m_grab.mode == Grab::Move || m_grab.mode == Grab::Resize) {
                    m_grab.startX = sx;
                    m_grab.startY = sy;
                    processCursorMotion(time, false);
                }
                return;
            }
        }
        if (m_grab.passToClient && seat->drag) {
            // the pressed program started drag and drop (Firefox moving a
            // tab): the drag goes to what is under the pointer, entering
            // each surface; only motion to the pressed one never showed the
            // drag a destination, the drop was cancelled and Firefox waited
            Hit h = hitTest(*this, cx, cy);
            if (h.surface) {
                if (seat->drag->focus != h.surface)
                    wlr_seat_pointer_notify_enter(seat, h.surface, h.sx, h.sy);
                wlr_seat_pointer_notify_motion(seat, time, h.sx, h.sy);
            } else if (seat->drag->focus) {
                wlr_seat_pointer_notify_clear_focus(seat);
            }
            return;
        }
        if (m_grab.passToClient && m_pointerFocusSurface && m_grabBuffer) {
            // implicit grab: motion goes to the pressed surface, relative to
            // where it is now (gkrellm moves its own window while dragged)
            double sx, sy;
            bufferLocal(m_grabBuffer, cx, cy, &sx, &sy);
            wlr_seat_pointer_notify_motion(seat, time, sx, sy);
        }
        return;
    }
    case Grab::FrameButton: {
        Window *w = m_grab.win;
        FrameHit fh = w->frame->hit(cx - w->x, cy - w->y);
        bool inside = fh.part == FramePart::Button && fh.button == m_grab.frameButton;
        w->frame->setPressedButton(inside ? m_grab.frameButton : -1);
        return;
    }
    case Grab::Menu:
    case Grab::None:
        break;
    }

    // the volume slider: dragged, or the pointer over it
    if (volumeSlider && volumeSlider->visible() && (volumeSlider->dragging() || volumeSlider->contains(cx, cy))) {
        volumeSlider->motion(cy);
        wlr_seat_pointer_notify_clear_focus(seat);
        m_pointerFocusSurface = nullptr;
        setCursorImage("default");
        return;
    }

    // menus are on top of everything
    if (Menu *m = openMenu()) {
        if (Menu *under = m->menuAt(cx, cy)) {
            int idx = under->itemAt(cx, cy);
            if (idx >= 0)
                under->select(idx, false);
            if (m_grab.mode == Grab::Menu)
                m_grab.moved = true;
            wlr_seat_pointer_notify_clear_focus(seat);
            m_pointerFocusSurface = nullptr;
            setCursorImage("default");
            return;
        }
    }

    if (toolbarOnTop(*this, cx, cy)) {
        toolbar->motion(cx, cy);
        if (slit)
            slit->motion(cx, cy); // left the slit for the toolbar
        if (m_grab.mode == Grab::None) {
            tipOff.keep = true;
            updateTooltip(*this, Hit{}, cx, cy);
        }
        wlr_seat_pointer_notify_clear_focus(seat);
        m_pointerFocusSurface = nullptr;
        setCursorImage("default");
        return;
    }
    if (toolbar)
        toolbar->motion(cx, cy);
    if (slit)
        slit->motion(cx, cy);

    Hit h = hitTest(*this, cx, cy);
    if (m_grab.mode == Grab::None) {
        tipOff.keep = true;
        updateTooltip(*this, h, cx, cy);
    }
    if (h.surface) {
        if (m_pointerFocusSurface != h.surface || seat->pointer_state.focused_surface != h.surface)
            wlr_seat_pointer_notify_enter(seat, h.surface, h.sx, h.sy);
        wlr_seat_pointer_notify_motion(seat, time, h.sx, h.sy);
        m_pointerFocusSurface = h.surface;
    } else {
        wlr_seat_pointer_notify_clear_focus(seat);
        m_pointerFocusSurface = nullptr;
        if (h.win) {
            // show what dragging here would do: the Move1 binding of this
            // part decides (resize from an edge/corner, or move)
            uint32_t edges = dragResizeEdges(*this, h.win, h.frame, cx, cy, currentModifiers());
            setCursorImage(edges ? edgeCursor(edges) : "default");
        } else {
            setCursorImage("default");
        }
    }

    // tabFocusModel SloppyTabFocus: hovering a tab makes that client the
    // active one (FluxboxWindow::enterNotifyEvent with MouseTabFocus); the
    // window keeps its focus state
    if (mouseTabFocus && h.win && from_device && m_grab.mode == Grab::None && h.frame.part == FramePart::Label &&
        h.frame.tab >= 0 && h.frame.tab < static_cast<int>(h.win->clients.size()) &&
        static_cast<size_t>(h.frame.tab) != h.win->activeIndex)
        h.win->activateTab(h.frame.tab);

    // focus follows mouse
    if (focusModel != FocusModel::Click && h.win && h.win != focused && from_device && !locked &&
        h.win->isVisible() && !h.win->focusHidden) {
        focusWindow(h.win, false);
        if (config.scrBool("autoRaise", true)) {
            m_autoRaiseTarget = h.win;
            if (!m_autoRaiseTimer)
                m_autoRaiseTimer = wl_event_loop_add_timer(loop, [](void *d) -> int {
                    auto *s = static_cast<Server *>(d);
                    if (s->m_autoRaiseTarget && s->m_autoRaiseTarget == s->focused)
                        s->m_autoRaiseTarget->raise();
                    return 0;
                }, this);
            wl_event_source_timer_update(m_autoRaiseTimer,
                                         std::max(1, config.integer("session.autoRaiseDelay", 250)));
        }
    }
    if (h.tag && h.tag->kind == NodeTag::LayerSurface && focusModel != FocusModel::Click) {
        // hovering a panel does not steal focus from windows
    }
}

void Server::onCursorButton(wlr_pointer_button_event *ev) {
    wlr_idle_notifier_v1_notify_activity(idleNotifier, seat);
    if (screenIdle)
        screenIdle->activity();
    bool pressed = ev->state == WL_POINTER_BUTTON_STATE_PRESSED;
    int button = xButton(ev->button);
    double cx = cursor->x, cy = cursor->y;
    FBWL_TRACE(Focus, "focus: button %d %s at %.0f,%.0f", button, pressed ? "pressed" : "released", cx, cy);
    if (pressed && tooltip)
        tooltip->click();
    unsigned mods = currentModifiers();

    if (locked) {
        if (pressed && !lockerRunning())
            lockScreen("a click while no lock screen runs");
        wlr_seat_pointer_notify_button(seat, ev->time_msec, ev->button, ev->state);
        return;
    }
    // a text dialog: dragging its title moves it (like fluxbox'
    // TextDialog), another click in it does nothing, one outside closes it
    // (and acts on what is under the pointer, like with menus)
    if (dialog && !pressed && dialog->moving()) {
        dialog->endMove();
        return;
    }
    if (dialog && pressed) {
        if (dialog->contains(cx, cy)) {
            if (button == 1 && dialog->onTitle(cx, cy))
                dialog->startMove(cx, cy);
            return;
        }
        closeDialog();
    }

    // --- active grabs --------------------------------------------------------------------
    if (m_grab.mode == Grab::Move || m_grab.mode == Grab::Resize) {
        if (!pressed)
            endGrab(false);
        return;
    }
    if (m_grab.mode == Grab::Tabbing) {
        if (pressed)
            return;
        Window *src = m_grab.win;
        Client *c = m_grab.client;
        bool ok = src && c && std::find(windows.begin(), windows.end(), src) != windows.end() && src->indexOf(c) >= 0;
        TabDrop d = ok ? tabDropAt(cx, cy) : TabDrop{}; // what the outline showed
        endGrab(false);
        if (!ok)
            return;
        switch (d.kind) {
        case TabDrop::Attach:
            d.target->attachClient(c, true, d.pos);
            focusWindow(d.target, true);
            break;
        case TabDrop::Reorder:
            src->moveClientTo(c, d.pos);
            src->activateClient(c);
            break;
        case TabDrop::Detach:
            src->detachClient(c);
            if (c->window)
                c->window->move(d.box.x, d.box.y);
            break;
        case TabDrop::Move:
            src->move(d.box.x, d.box.y);
            break;
        case TabDrop::None:
            break;
        }
        return;
    }
    if (m_grab.mode == Grab::FrameButton) {
        if (pressed)
            return;
        Window *w = m_grab.win;
        int idx = m_grab.frameButton;
        int btn = m_grab.button;
        m_grab.mode = Grab::None;
        m_grab.win = nullptr;
        if (!w || std::find(windows.begin(), windows.end(), w) == windows.end())
            return;
        w->frame->setPressedButton(-1);
        FrameHit fh = w->frame->hit(cx - w->x, cy - w->y);
        if (fh.part != FramePart::Button || fh.button != idx || idx >= static_cast<int>(w->frame->buttons.size()))
            return;
        switch (w->frame->buttons[idx].type) {
        case ButtonType::Close: w->close(); break;
        case ButtonType::Minimize: w->iconify(); break;
        case ButtonType::Maximize:
            if (btn == 2)
                w->maximize(false, true);
            else if (btn == 3)
                w->maximize(true, false);
            else
                w->maximize(true, true);
            break;
        case ButtonType::Shade: w->setShaded(!w->shaded); break;
        case ButtonType::Stick: w->setSticky(!w->sticky); break;
        case ButtonType::MenuIcon: showWindowMenu(w, static_cast<int>(cx), static_cast<int>(cy), false); break;
        case ButtonType::LHalf:
        case ButtonType::RHalf: {
            Output *o = outputForWindow(w);
            if (!o)
                break;
            wlr_box a = usableArea(o);
            bool left = w->frame->buttons[idx].type == ButtonType::LHalf;
            w->setMaximized(false, false);
            w->moveResizeFrame(left ? a.x : a.x + a.width / 2, a.y, a.width / 2, a.height);
            break;
        }
        }
        return;
    }
    if (m_grab.mode == Grab::Pending) {
        if (pressed) {
            // another button while one is held: forward if it was a client press
            if (m_grab.passToClient)
                wlr_seat_pointer_notify_button(seat, ev->time_msec, ev->button, ev->state);
            return;
        }
        Grab g = m_grab;
        m_grab.mode = Grab::None;
        FBWL_TRACE(Focus, "focus: button %d released: %s", button,
                   g.moved ? "it moved since the press (no click)" : button == g.button ? "a click" : "another button");
        if (g.passToClient)
            wlr_seat_pointer_notify_button(seat, ev->time_msec, ev->button, ev->state);
        if (!g.moved && button == g.button) {
            // Click<N>: press and release without moving
            Window *w = g.win;
            if (w && std::find(windows.begin(), windows.end(), w) == windows.end())
                w = nullptr;
            CmdContext ctx;
            ctx.win = w;
            ctx.client = g.client;
            ctx.fromMouse = true;
            ctx.button = button;
            ctx.x = cx;
            ctx.y = cy;
            for (unsigned c : {CTX_TAB, CTX_TITLEBAR, CTX_LEFTGRIP, CTX_RIGHTGRIP, CTX_WINDOWBORDER, CTX_WINDOW,
                               CTX_DESKTOP, CTX_TOOLBAR, CTX_ICONBUTTON}) {
                if (!(g.context & c))
                    continue;
                ctx.context = c;
                if (Command *cmd = keys->findMouse(KeyStep::MouseClick, button, g.mods, c, false)) {
                    cmd->execute(*this, ctx);
                    break;
                }
                if (Command *cmd = keys->findMouse(KeyStep::MouseRelease, button, g.mods, c, false)) {
                    cmd->execute(*this, ctx);
                    break;
                }
            }
            // toolbar buttons act on release
            if ((g.context & CTX_TOOLBAR) && toolbar)
                toolbar->button(cx, cy, button, false);
        }
        processCursorMotion(ev->time_msec, false);
        return;
    }

    // --- the volume slider ------------------------------------------------------------------
    if (volumeSlider && volumeSlider->visible()) {
        if (!pressed && volumeSlider->dragging()) {
            volumeSlider->release();
            return;
        }
        if (volumeSlider->contains(cx, cy)) {
            if (pressed)
                volumeSlider->press(cx, cy);
            return;
        }
        if (pressed) {
            bool onTool = volumeSlider->onTool(cx, cy);
            hideMenus();
            if (onTool) {
                // the tool again: closed, that is all (not opened again
                // by the release)
                m_grab.context = 0;
                return;
            }
            // continue: the click also acts on what is under the pointer
        }
    }

    // --- menus ------------------------------------------------------------------------------
    if (Menu *m = openMenu()) {
        Menu *under = m->menuAt(cx, cy);
        if (under) {
            if (pressed) {
                m_grab.mode = Grab::Menu;
                m_grab.moved = false;
                int idx = under->itemAt(cx, cy);
                if (idx >= 0)
                    under->select(idx, true);
            } else {
                bool activate = m_grab.mode == Grab::Menu || m_grab.moved;
                m_grab.mode = Grab::None;
                int idx = under->itemAt(cx, cy);
                // a number item: the button changes it (left less, right more)
                if (activate && idx >= 0 && !under->clickInt(idx, button, ev->time_msec))
                    under->activate(idx, false);
            }
            return;
        }
        if (pressed) {
            hideMenus();
            // continue: the click also acts on what is under the pointer
        } else {
            if (m_grab.mode == Grab::Menu)
                m_grab.mode = Grab::None;
            return;
        }
    }
    if (!pressed) {
        // stray release (press went to a client or toolbar)
        if (toolbarOnTop(*this, cx, cy) && m_grab.context == CTX_TOOLBAR) {
            toolbar->button(cx, cy, button, false);
            m_grab.context = 0;
            return;
        }
        wlr_seat_pointer_notify_button(seat, ev->time_msec, ev->button, ev->state);
        return;
    }

    // --- press ------------------------------------------------------------------------------
    bool is_double = false;
    uint32_t dbl = static_cast<uint32_t>(std::max(0, config.integer("session.doubleClickInterval", 250)));

    auto runBinding = [&](const std::vector<unsigned> &ctxs, Window *w, Client *c, uint32_t edges,
                          unsigned &matched, bool dbl_click) -> bool {
        CmdContext ctx;
        ctx.win = w;
        ctx.client = c;
        ctx.fromMouse = true;
        ctx.button = button;
        ctx.x = cx;
        ctx.y = cy;
        ctx.edges = edges;
        for (unsigned cm : ctxs) {
            Command *cmd = nullptr;
            if (dbl_click)
                cmd = keys->findMouse(KeyStep::MousePress, button, mods, cm, true);
            if (!cmd)
                cmd = keys->findMouse(KeyStep::MousePress, button, mods, cm, false);
            if (cmd) {
                ctx.context = cm;
                matched = cm;
                cmd->execute(*this, ctx);
                return true;
            }
        }
        return false;
    };

    // toolbar
    if (toolbarOnTop(*this, cx, cy)) {
        Window *iw = toolbar->windowAt(cx, cy);
        FBWL_TRACE(Focus, "focus: button %d pressed on the toolbar%s%s%s", button, iw ? " (the iconbar button of \"" : "",
                   iw ? iw->title().c_str() : "", iw ? "\")" : "");
        std::vector<unsigned> ctxs;
        if (iw)
            ctxs.push_back(CTX_ICONBUTTON);
        ctxs.push_back(CTX_TOOLBAR);
        is_double = m_lastClick.button == button && m_lastClick.context == CTX_TOOLBAR &&
                    ev->time_msec - m_lastClick.time < dbl;
        m_lastClick = {ev->time_msec, button, CTX_TOOLBAR, nullptr};
        unsigned matched = 0;
        // a system tray icon gets its clicks before OnToolbar bindings
        bool tray_icon = toolbar->trayItemAt(cx, cy) != nullptr;
        if (tray_icon || !runBinding(ctxs, iw, nullptr, 0, matched, is_double))
            toolbar->button(cx, cy, button, true);
        m_grab = Grab{};
        m_grab.mode = Grab::Pending;
        m_grab.context = CTX_TOOLBAR | (iw ? unsigned(CTX_ICONBUTTON) : 0u);
        m_grab.button = button;
        m_grab.mods = mods;
        m_grab.startX = cx;
        m_grab.startY = cy;
        m_grab.win = iw;
        return;
    }

    Hit h = hitTest(*this, cx, cy);

    // the slit: a dock app gets the click; on the slit itself OnSlit
    // bindings, else the right button shows its menu (like fluxbox)
    if (h.tag && h.tag->kind == NodeTag::Slit) {
        if (h.surface) {
            wlr_seat_pointer_notify_button(seat, ev->time_msec, ev->button, ev->state);
            return;
        }
        unsigned matched = 0;
        if (!runBinding({CTX_SLIT}, nullptr, nullptr, 0, matched, false) && button == 3)
            showTrayMenu(buildSlitMenu(*this), static_cast<int>(cx), static_cast<int>(cy));
        return;
    }

    // layer surfaces and override redirect windows get the click directly
    if (h.tag && (h.tag->kind == NodeTag::LayerSurface || h.tag->kind == NodeTag::Unmanaged)) {
        if (h.tag->kind == NodeTag::LayerSurface) {
            auto *ls = static_cast<LayerSurface *>(h.tag->ptr);
            if (ls->wantsKeyboard())
                focusLayer(ls);
        }
        wlr_seat_pointer_notify_button(seat, ev->time_msec, ev->button, ev->state);
        return;
    }

    if (!h.win) {
        // desktop
        is_double = m_lastClick.button == button && m_lastClick.context == CTX_DESKTOP &&
                    ev->time_msec - m_lastClick.time < dbl;
        m_lastClick = {ev->time_msec, button, CTX_DESKTOP, nullptr};
        unsigned matched = 0;
        runBinding({CTX_DESKTOP}, nullptr, nullptr, 0, matched, is_double);
        if (m_grab.mode == Grab::None) {
            m_grab = Grab{};
            m_grab.mode = Grab::Pending;
            m_grab.context = CTX_DESKTOP;
            m_grab.button = button;
            m_grab.mods = mods;
            m_grab.startX = cx;
            m_grab.startY = cy;
        }
        if (h.surface) // e.g. a desktop layer client without tag
            wlr_seat_pointer_notify_button(seat, ev->time_msec, ev->button, ev->state);
        return;
    }

    Window *w = h.win;
    const FrameHit &fh = h.frame;
    Client *tab_client = nullptr;
    if (fh.part == FramePart::Label && fh.tab >= 0 && fh.tab < static_cast<int>(w->clients.size()))
        tab_client = w->clients[fh.tab];

    // click to focus (and raise) like FluxboxWindow::buttonPressEvent
    if (button == 1 || focusModel == FocusModel::Click) {
        bool raise = config.scrBool("clickRaises", true) || fh.part != FramePart::Client;
        if (focused != w || raise)
            focusWindow(w, raise && button == 1);
        else if (raise && button == 1)
            w->raise();
    }

    std::vector<unsigned> ctxs = contextsFor(fh);
    unsigned ctx_bits = 0;
    for (unsigned c : ctxs)
        ctx_bits |= c;
    is_double = m_lastClick.button == button && m_lastClick.win == w && m_lastClick.context == ctx_bits &&
                ev->time_msec - m_lastClick.time < dbl;
    m_lastClick = {ev->time_msec, button, ctx_bits, w};

    m_grab = Grab{};
    unsigned matched = 0;
    bool consumed_client = false;
    // Like fluxbox' WinButton, a plain click on a titlebar button belongs to
    // the button: bindings such as "OnTitlebar Mouse1" must not swallow it.
    // Bindings with modifiers ("OnWindow Mod1 Mouse1") still apply.
    bool plain_button_click = fh.part == FramePart::Button && mods == 0 && button >= 1 && button <= 3;
    bool had_binding = !plain_button_click && runBinding(ctxs, w, tab_client, fh.edges, matched, is_double);
    if (had_binding && fh.part == FramePart::Client && mods != 0)
        consumed_client = true; // e.g. "OnWindow Mod1 Mouse1" is not seen by the client

    if (m_grab.mode != Grab::None) {
        // the binding started a move/resize/tab drag
        if (m_grab.mode == Grab::Move || m_grab.mode == Grab::Resize) {
            m_grab.startX = cx;
            m_grab.startY = cy;
        }
        return;
    }
    if (std::find(windows.begin(), windows.end(), w) == windows.end())
        return; // e.g. closed by the binding

    if (fh.part == FramePart::Button && !had_binding) {
        m_grab.mode = Grab::FrameButton;
        m_grab.win = w;
        m_grab.frameButton = fh.button;
        m_grab.button = button;
        w->frame->setPressedButton(fh.button);
        return;
    }

    m_grab.mode = Grab::Pending;
    m_grab.win = w;
    m_grab.client = tab_client;
    m_grab.context = ctx_bits;
    m_grab.button = button;
    m_grab.mods = mods;
    m_grab.edges = fh.edges;
    m_grab.startX = cx;
    m_grab.startY = cy;
    setGrabBuffer(nullptr);
    if (fh.part == FramePart::Client && !consumed_client && h.surface) {
        m_grab.passToClient = true;
        setGrabBuffer(h.buffer);
        if (seat->pointer_state.focused_surface != h.surface)
            wlr_seat_pointer_notify_enter(seat, h.surface, h.sx, h.sy);
        m_pointerFocusSurface = h.surface;
        wlr_seat_pointer_notify_button(seat, ev->time_msec, ev->button, ev->state);
    }
}

void Server::onCursorAxis(wlr_pointer_axis_event *ev) {
    wlr_idle_notifier_v1_notify_activity(idleNotifier, seat);
    if (screenIdle)
        screenIdle->activity();
    double cx = cursor->x, cy = cursor->y;
    if (locked) {
        wlr_seat_pointer_notify_axis(seat, ev->time_msec, ev->orientation, ev->delta, ev->delta_discrete,
                                     ev->source, ev->relative_direction);
        return;
    }
    // translate to fluxbox' Mouse4..7 buttons, one per wheel click (120 units)
    static double acc_v = 0, acc_h = 0;
    double &acc = ev->orientation == WL_POINTER_AXIS_VERTICAL_SCROLL ? acc_v : acc_h;
    int steps = 0;
    if (ev->delta_discrete != 0) {
        acc += ev->delta_discrete;
        steps = static_cast<int>(acc / 120);
        acc -= steps * 120;
    } else {
        acc += ev->delta * 8; // ~15 units of smooth scroll per step
        steps = static_cast<int>(acc / 120);
        acc -= steps * 120;
    }
    unsigned mods = currentModifiers();

    if (volumeSlider && volumeSlider->contains(cx, cy)) {
        if (steps != 0)
            volumeSlider->scroll(steps);
        return;
    }
    if (Menu *m = openMenu()) {
        if (Menu *under = m->menuAt(cx, cy)) {
            if (under->scrollAt(cx, cy, steps))
                return; // a number item (Height: 23) takes the wheel
            for (int i = 0; i < std::abs(steps); ++i)
                under->handleKey(steps < 0 ? XKB_KEY_Up : XKB_KEY_Down);
            return;
        }
    }

    // the wheel over the volume tool changes the volume
    if (toolbar && toolbarOnTop(*this, cx, cy) && toolbar->scrollAt(cx, cy, steps))
        return;
    // the wheel over a system tray icon goes to its application (volume,
    // ...), not to OnToolbar bindings
    if (tray && toolbarOnTop(*this, cx, cy)) {
        if (Tray::Item *item = toolbar->trayItemAt(cx, cy)) {
            // like KDE's tray: 120 per wheel step, positive up (or left)
            if (steps != 0)
                tray->scroll(*item, -steps * 120, ev->orientation != WL_POINTER_AXIS_VERTICAL_SCROLL);
            return;
        }
    }

    auto bindingFor = [&](int step_sign, unsigned ctx) -> Command * {
        int b = ev->orientation == WL_POINTER_AXIS_VERTICAL_SCROLL ? (step_sign < 0 ? 4 : 5) : (step_sign < 0 ? 6 : 7);
        return keys->findMouse(KeyStep::MousePress, b, mods, ctx, false);
    };
    auto run = [&](const std::vector<unsigned> &ctxs, Window *w) -> bool {
        if (steps == 0) {
            // swallow smooth scroll fragments if a binding would take them
            int sgn = ev->delta < 0 ? -1 : 1;
            for (unsigned c : ctxs)
                if (bindingFor(sgn, c))
                    return true;
            return false;
        }
        for (unsigned c : ctxs) {
            if (Command *cmd = bindingFor(steps, c)) {
                CmdContext ctx;
                ctx.win = w;
                ctx.fromMouse = true;
                ctx.x = cx;
                ctx.y = cy;
                ctx.context = c;
                for (int i = 0; i < std::abs(steps); ++i)
                    cmd->execute(*this, ctx);
                return true;
            }
        }
        return false;
    };

    if (toolbarOnTop(*this, cx, cy)) {
        Window *iw = toolbar->windowAt(cx, cy);
        std::vector<unsigned> ctxs;
        if (iw)
            ctxs.push_back(CTX_ICONBUTTON);
        ctxs.push_back(CTX_TOOLBAR);
        run(ctxs, iw);
        return;
    }
    Hit h = hitTest(*this, cx, cy);
    if (h.win) {
        std::vector<unsigned> ctxs = contextsFor(h.frame);
        // plain scrolling over the client goes to the client
        bool client_area = h.frame.part == FramePart::Client;
        if ((!client_area || mods != 0) && run(ctxs, h.win))
            return;
    } else if (!h.surface || (h.tag == nullptr)) {
        if (run({CTX_DESKTOP}, nullptr))
            return;
    }
    wlr_seat_pointer_notify_axis(seat, ev->time_msec, ev->orientation, ev->delta, ev->delta_discrete,
                                 ev->source, ev->relative_direction);
}

// --- interactive operations ---------------------------------------------------------------------

void Server::beginMove(Window *w) {
    if (!w || w->fullscreen || locked)
        return;
    if (w->isMaximized() && config.scrBool("maxDisableMove", false))
        return;
    hideMenus();
    FBWL_TRACE(Grab, "grab: move \"%s\"", w->title().c_str());
    m_grab.mode = Grab::Move;
    m_grab.win = w;
    m_grab.startX = cursor->x;
    m_grab.startY = cursor->y;
    m_grab.winX = w->x;
    m_grab.winY = w->y;
    wlr_seat_pointer_notify_clear_focus(seat);
    m_pointerFocusSurface = nullptr;
    setCursorImage("fleur"); // the move cursor fluxbox uses (XC_fleur)
}

void Server::beginResize(Window *w, uint32_t edges) {
    if (!w || w->fullscreen || locked || w->shaded)
        return;
    if (w->isMaximized() && config.scrBool("maxDisableResize", false))
        return;
    if (edges == 0)
        edges = WLR_EDGE_BOTTOM | WLR_EDGE_RIGHT;
    hideMenus();
    if (w->maxH || w->maxV) {
        // resizing a maximized window keeps its current geometry
        w->maxH = w->maxV = false;
        for (Client *c : w->clients) {
            c->setMaximized(false, false);
            c->setTiled(0);
        }
    }
    FBWL_TRACE(Grab, "grab: resize \"%s\" edges 0x%x", w->title().c_str(), edges);
    m_grab.mode = Grab::Resize;
    m_grab.win = w;
    m_grab.edges = edges;
    m_grab.startX = cursor->x;
    m_grab.startY = cursor->y;
    m_grab.winX = w->x;
    m_grab.winY = w->y;
    m_grab.winW = w->w;
    m_grab.winH = w->h;
    {
        Client *ac = w->active();
        m_grab.outline = ac && ac->kind() == Client::Kind::Xwayland && !config.scrBool("opaqueResize", false);
        m_grab.pendW = 0;
        m_grab.pendH = 0;
    }
    w->resizeEdges = edges;
    w->resizeAnchorX = w->x + w->frameWidth();
    w->resizeAnchorY = w->y + w->frameHeight();
    for (Client *c : w->clients)
        c->setResizing(true);
    wlr_seat_pointer_notify_clear_focus(seat);
    m_pointerFocusSurface = nullptr;
    setCursorImage(edgeCursor(edges));
}

void Server::beginTabbing(Window *w, Client *c) {
    if (!w || !c || locked)
        return;
    hideMenus();
    m_grab.mode = Grab::Tabbing;
    m_grab.win = w;
    m_grab.client = c;
    m_grab.startX = cursor->x;
    m_grab.startY = cursor->y;
    wlr_seat_pointer_notify_clear_focus(seat);
    m_pointerFocusSurface = nullptr;
    setCursorImage("dnd-move");
    // the dragged tab under the pointer: its label in the focused look,
    // with its icon and title (the width of its tab, within 80..300)
    const WindowTheme &th = theme.window;
    int tw = 160, th_h = std::max(8, th.buttonSize());
    int idx = w->indexOf(c);
    if (idx >= 0 && idx < static_cast<int>(w->frame->tabs.size()))
        tw = w->frame->tabs[idx].w;
    tw = std::clamp(tw, 80, 300);
    if (!m_tabGhost)
        m_tabGhost = std::make_unique<SceneImage>(dragTree);
    wlr_scene_node_set_position(&dragTree->node, static_cast<int>(cursor->x), static_cast<int>(cursor->y));
    std::string title = w->clients.size() > 1 ? c->displayTitle() : w->title();
    double scale = renderScale;
    m_tabGhost->draw(tw + 2, th_h + 2, scale, [&](cairo_t *cr) {
        cairo_set_source_rgb(cr, th.focus.borderColor.rf(), th.focus.borderColor.gf(), th.focus.borderColor.bf());
        cairo_paint(cr);
        th.focus.label.render(cr, 1, 1, tw, th_h, scale);
        int tx = 1, tww = tw;
        int m = std::max(1, th_h / 8), side = th_h - 2 * m;
        if (side >= 4 && config.scrBool("tabs.usePixmap", true))
            if (cairo_surface_t *ic = c->icon(static_cast<int>(std::lround(side * scale)))) {
                paintIcon(cr, ic, 1 + m, 1 + m, side);
                tx += side + m;
                tww -= side + m;
            }
        th.font.drawInBox(cr, title, tx, 1, tww, th_h, th.justify, th.focus.labelText, th.bevelWidth + 1);
    });
    m_tabGhost->setPosition(14, 14); // beside the pointer, not under it
    m_tabGhost->setOpacity(0.85f);
    m_tabGhost->setEnabled(true);
    showTabDrag(cursor->x, cursor->y);
}

Server::TabDrop Server::tabDropAt(double cx, double cy) {
    TabDrop d;
    Window *src = m_grab.win;
    if (!src)
        return d;
    // the outline and the marker are not what is under the pointer
    bool outline = m_outline && m_outline->node.enabled;
    bool marker = m_tabMarker && m_tabMarker->node.enabled;
    if (outline)
        wlr_scene_node_set_enabled(&m_outline->node, false);
    if (marker)
        wlr_scene_node_set_enabled(&m_tabMarker->node, false);
    Hit h = hitTest(*this, cx, cy); // the dragged tab (dragTree) does not count there
    if (outline)
        wlr_scene_node_set_enabled(&m_outline->node, true);
    if (marker)
        wlr_scene_node_set_enabled(&m_tabMarker->node, true);
    bool titlebar_only = toLower(config.str("session.tabsAttachArea", "Window")) == "titlebar";
    bool on_title = h.frame.part == FramePart::Titlebar || h.frame.part == FramePart::Label;
    // over a titlebar's tabs: the spot between them, by their middles
    auto spot = [&](Window *w) {
        const Frame &f = *w->frame;
        int n = static_cast<int>(f.tabs.size());
        if (n == 0)
            return;
        double lx = cx - w->x - f.borderWidth;
        int pos = n;
        for (int i = 0; i < n; ++i)
            if (lx < f.tabs[i].x + f.tabs[i].w / 2.0) {
                pos = i;
                break;
            }
        int mx = pos < n ? f.tabs[pos].x : f.tabs[n - 1].x + f.tabs[n - 1].w;
        int bev = theme.window.bevelWidth;
        d.pos = pos;
        d.marker = {w->x + f.borderWidth + mx - 2, w->y + f.borderWidth + bev, 4, std::max(4, f.buttonSize)};
    };
    if (h.win && h.win != src && (!h.win->tabbable || !src->tabbable)) {
        // apps [Tab] {no}: no tab group with it
    } else if (h.win && h.win != src && (!titlebar_only || on_title)) {
        d.kind = TabDrop::Attach;
        d.target = h.win;
        d.box = h.win->frameBox();
        if (on_title)
            spot(h.win);
    } else if (h.win == src && on_title && src->clients.size() > 1 && m_grab.client) {
        // along its own tabs: moved there, unless that is where it is
        spot(src);
        int cur = src->indexOf(m_grab.client);
        if (d.pos >= 0 && d.pos != cur && d.pos != cur + 1) {
            d.kind = TabDrop::Reorder;
            d.target = src;
        } else {
            d.pos = -1;
        }
    } else if (!h.win) {
        d.kind = src->clients.size() > 1 ? TabDrop::Detach : TabDrop::Move;
        d.box = {static_cast<int>(cx), static_cast<int>(cy), src->frameWidth(), src->frameHeight()};
        // a tab detached gets the size it had before it joined (Window::detachClient)
        Client *c = m_grab.client;
        if (d.kind == TabDrop::Detach && c && c->ownW > 0 && c->ownH > 0) {
            d.box.width = c->ownW + src->frame->left + src->frame->right;
            d.box.height = c->ownH + src->frame->top + src->frame->bottom;
        }
    }
    return d;
}

void Server::showTabDrag(double cx, double cy) {
    m_tabDrop = tabDropAt(cx, cy);
    if (m_tabDrop.kind == TabDrop::None || m_tabDrop.kind == TabDrop::Reorder)
        showResizeOutline(nullptr);
    else
        showResizeOutline(&m_tabDrop.box);
    if (!m_tabMarker) {
        const float white[4] = {0.95f, 0.95f, 0.95f, 0.95f};
        m_tabMarker = wlr_scene_rect_create(menuTree, 4, 4, white);
    }
    bool marker = m_tabDrop.pos >= 0 && m_tabDrop.kind != TabDrop::None;
    wlr_scene_node_set_enabled(&m_tabMarker->node, marker);
    if (marker) {
        const wlr_box &b = m_tabDrop.marker;
        wlr_scene_rect_set_size(m_tabMarker, b.width, b.height);
        wlr_scene_node_set_position(&m_tabMarker->node, b.x, b.y);
        wlr_scene_node_raise_to_top(&m_tabMarker->node);
    }
}

void Server::hideTabDrag() {
    showResizeOutline(nullptr);
    if (m_tabMarker)
        wlr_scene_node_set_enabled(&m_tabMarker->node, false);
    if (m_tabGhost)
        m_tabGhost->setEnabled(false);
    m_tabDrop = {};
}

std::string Server::describeTabDrag() const {
    if (m_grab.mode != Grab::Tabbing)
        return "none\n";
    const char *k[] = {"nowhere", "attach", "detach", "move", "reorder"};
    std::string out = std::string("kind=") + k[m_tabDrop.kind];
    if (m_tabDrop.target)
        out += "\ttarget=" + m_tabDrop.target->title();
    if (m_tabDrop.pos >= 0 && m_tabDrop.kind != TabDrop::None)
        out += "\tpos=" + std::to_string(m_tabDrop.pos);
    if (m_tabDrop.kind != TabDrop::None && m_tabDrop.kind != TabDrop::Reorder) {
        const wlr_box &b = m_tabDrop.box;
        out += "\toutline=" + std::to_string(b.x) + "," + std::to_string(b.y) + "," + std::to_string(b.width) + "x" +
               std::to_string(b.height);
    }
    out += std::string("\tghost=") + (m_tabGhost && m_tabGhost->node()->enabled ? "1" : "0");
    return out + "\n";
}

void Server::applyPendingResize() {
    if (m_grab.mode != Grab::Resize || !m_grab.resizePending)
        return;
    m_grab.resizePending = false;
    Window *w = m_grab.win;
    if (!w || std::find(windows.begin(), windows.end(), w) == windows.end())
        return;
    Client *c = w->active();
    if (c && c->kind() != Client::Kind::Xwayland && !w->shaded) {
        // a Wayland client: give it the size, the frame follows when it has
        // drawn it (Window::clientCommitted), so no frame background shows
        // around a client that is still drawing the previous size
        for (Client *cl : w->clients)
            cl->configure(w->x + w->frame->left, w->y + w->frame->top, m_grab.pendW, m_grab.pendH);
        return;
    }
    // X11 clients cannot be followed (their size is ours) and XWayland
    // shows the new size at once, empty until the client has drawn it. Like
    // fluxbox (opaqueResize: false, its default) show an outline and resize
    // on release; with opaqueResize the frame moves now and the client's
    // last picture is stretched until it has drawn.
    if (m_grab.outline) {
        wlr_box fb = {m_grab.pendX, m_grab.pendY, w->frame->left + m_grab.pendW + w->frame->right,
                      w->frame->top + m_grab.pendH + w->frame->bottom};
        showResizeOutline(&fb);
        return;
    }
    w->moveResize(m_grab.pendX, m_grab.pendY, m_grab.pendW, m_grab.pendH);
    for (Client *cl : w->clients)
        cl->updateShownSize();
}

void Server::showResizeOutline(const wlr_box *fb) {
    if (!fb) {
        if (m_outline)
            wlr_scene_node_set_enabled(&m_outline->node, false);
        return;
    }
    if (!m_outline) {
        m_outline = wlr_scene_tree_create(menuTree);
        const float white[4] = {0.95f, 0.95f, 0.95f, 0.95f};
        for (auto &r : m_outlineRects)
            r = wlr_scene_rect_create(m_outline, 1, 1, white);
    }
    const int t = 2;
    wlr_scene_node_set_enabled(&m_outline->node, true);
    wlr_scene_node_raise_to_top(&m_outline->node);
    wlr_scene_node_set_position(&m_outline->node, fb->x, fb->y);
    int W = std::max(fb->width, 2 * t), H = std::max(fb->height, 2 * t);
    wlr_scene_rect_set_size(m_outlineRects[0], W, t);                      // top
    wlr_scene_node_set_position(&m_outlineRects[0]->node, 0, 0);
    wlr_scene_rect_set_size(m_outlineRects[1], W, t);                      // bottom
    wlr_scene_node_set_position(&m_outlineRects[1]->node, 0, H - t);
    wlr_scene_rect_set_size(m_outlineRects[2], t, H - 2 * t);              // left
    wlr_scene_node_set_position(&m_outlineRects[2]->node, 0, t);
    wlr_scene_rect_set_size(m_outlineRects[3], t, H - 2 * t);              // right
    wlr_scene_node_set_position(&m_outlineRects[3]->node, W - t, t);
}

void Server::endGrab(bool cancel) {
    applyPendingResize();
    if (m_grab.mode == Grab::Tabbing)
        hideTabDrag();
    if (m_grab.mode == Grab::Resize && m_grab.outline) {
        showResizeOutline(nullptr);
        Window *ow = m_grab.win;
        bool ok = ow && std::find(windows.begin(), windows.end(), ow) != windows.end();
        if (ok && !cancel && m_grab.pendW > 0 && m_grab.pendH > 0)
            ow->moveResize(m_grab.pendX, m_grab.pendY, m_grab.pendW, m_grab.pendH);
    }
    Window *w = m_grab.win;
    if (m_grab.mode == Grab::Move || m_grab.mode == Grab::Resize)
        FBWL_TRACE(Grab, "grab: end%s", cancel ? " (cancelled)" : "");
    bool alive = w && std::find(windows.begin(), windows.end(), w) != windows.end();
    if (m_grab.mode == Grab::Resize && alive) {
        for (Client *c : w->clients)
            c->setResizing(false);
        // a Wayland client's last size may come after this: keep the edges
        // a moment for it (Window::clientCommitted), X11 sizes are ours
        Client *c = w->active();
        if (c && c->kind() != Client::Kind::Xwayland)
            w->resizeEndMs = nowMsec();
        else
            w->resizeEdges = 0;
    }
    if (cancel && alive && m_grab.mode == Grab::Move)
        w->move(m_grab.winX, m_grab.winY);
    if (m_grab.mode == Grab::FrameButton && alive)
        w->frame->setPressedButton(-1);
    m_grab = Grab{};
    setCursorImage("default");
    if (cursor)
        processCursorMotion(nowMsec(), false);
}

bool Server::handleMouseBinding(KeyStep::Type type, int button, unsigned ctx, Window *win, bool &consumed) {
    consumed = false;
    if (!keys)
        return false;
    Command *cmd = keys->findMouse(type, button, currentModifiers(), ctx, false);
    if (!cmd)
        return false;
    CmdContext c;
    c.win = win;
    c.fromMouse = true;
    c.button = button;
    c.context = ctx;
    c.x = cursor->x;
    c.y = cursor->y;
    cmd->execute(*this, c);
    consumed = true;
    return true;
}

} // namespace fbwl
