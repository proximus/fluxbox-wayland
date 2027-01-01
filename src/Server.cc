// Server.cc - compositor setup, windows, focus, workspaces, outputs, menus.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Server.hh"
#include "Background.hh"
#include "Brightness.hh"
#include "Client.hh"
#include "ClientPattern.hh"
#include "Commands.hh"
#include "ForeignToplevel.hh"
#include "Image.hh"
#include "Ipc.hh"
#include "Keys.hh"
#include "LayerShell.hh"
#include "Menu.hh"
#include "Output.hh"
#include "ScreenIdle.hh"
#include "Clipboard.hh"
#include "FocusProtection.hh"
#include "Tooltip.hh"
#include "Tray.hh"
#include "OutputManagement.hh"
#include "OutputModes.hh"
#include "Remember.hh"
#include "StringUtil.hh"
#include "Logind.hh"
#include "Slit.hh"
#include "Process.hh"
#include "Spawn.hh"
#include "Hdr.hh"
#include "LevelOsd.hh"
#include "VolumeSlider.hh"
#include "Mpris.hh"
#include "Audio.hh"
#include "SyncBuffers.hh"
#include "TextDialog.hh"
#include "Trace.hh"
#include "Toolbar.hh"
#include "Window.hh"

#include <xkbcommon/xkbcommon-compose.h>
#include <algorithm>
#include <csignal>
#include <cmath>
#include <cstring>
#include <wayland-version.h>
#include <set>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>

namespace fbwl {

Server *g_server = nullptr;

// --- layers ------------------------------------------------------------------------

Layer layerFromFluxboxNumber(int n) {
    if (n <= 2)
        return Layer::AboveDock;
    if (n <= 4)
        return Layer::Dock;
    if (n <= 6)
        return Layer::Top;
    if (n <= 8)
        return Layer::Normal;
    if (n <= 10)
        return Layer::Bottom;
    return Layer::Desktop;
}

int layerToFluxboxNumber(Layer l) { return 2 + 2 * static_cast<int>(l); }

const char *layerName(Layer l) {
    switch (l) {
    case Layer::AboveDock: return "AboveDock";
    case Layer::Dock: return "Dock";
    case Layer::Top: return "Top";
    case Layer::Normal: return "Normal";
    case Layer::Bottom: return "Bottom";
    case Layer::Desktop: return "Desktop";
    default: return "Normal";
    }
}

bool parseLayer(const std::string &s, Layer &out) {
    std::string l = toLower(trim(s));
    if (l == "abovedock" || l == "menu") out = Layer::AboveDock;
    else if (l == "dock") out = Layer::Dock;
    else if (l == "top") out = Layer::Top;
    else if (l == "normal") out = Layer::Normal;
    else if (l == "bottom") out = Layer::Bottom;
    else if (l == "desktop") out = Layer::Desktop;
    else if (auto n = toInt(l)) out = layerFromFluxboxNumber(*n);
    else return false;
    return true;
}

// --- session lock ---------------------------------------------------------------------

struct Server::SessionLock {
    Server &s;
    wlr_session_lock_v1 *lock;
    Listener newSurface, unlock, destroy;
    // A lock surface goes away on its own when its monitor does (wlroots destroys it, the
    // client's wl_surface stays) or when the lock screen destroys it: its listeners on the
    // wl_surface must go with it, wlroots asserts that none are left when that is destroyed.
    struct Surface {
        wlr_output *output;
        wlr_scene_tree *tree;
        Listener map, commit, destroy;
        bool gone = false;
        bool pointed = false; // the pointer worked out once it was shown
    };
    std::vector<std::unique_ptr<Surface>> surfaces;
    std::vector<wlr_output *> shownOn; // outputs whose lock surface is mapped

    SessionLock(Server &srv, wlr_session_lock_v1 *l) : s(srv), lock(l) {
        newSurface.connect(&l->events.new_surface, [this](void *d) {
            auto *ls = static_cast<wlr_session_lock_surface_v1 *>(d);
            Output *o = ls->output ? static_cast<Output *>(ls->output->data) : nullptr;
            if (!o)
                return;
            std::erase_if(surfaces, [](const auto &e) { return e->gone; });
            auto e = std::make_unique<Surface>();
            Surface *sf = e.get();
            sf->output = ls->output;
            sf->tree = wlr_scene_subsurface_tree_create(s.lockTree, ls->surface);
            wlr_scene_node_set_position(&sf->tree->node, o->box.x, o->box.y);
            wlr_session_lock_surface_v1_configure(ls, o->box.width, o->box.height);
            // the pointer to it when it is under it, without waiting for the
            // mouse to move (keys and clicks go to it): at the first commit
            // it is mapped in, not at its map, which comes before the scene has
            // its picture (this listener comes after the scene's)
            sf->commit.connect(&ls->surface->events.commit, [this, ls, sf](void *) {
                if (sf->pointed || !ls->surface->mapped)
                    return;
                sf->pointed = true;
                s.processCursorMotion(s.nowMsec(), false);
            });
            sf->map.connect(&ls->surface->events.map, [this, ls, sf](void *) {
                s.setKeyboardFocus(ls->surface);
                if (std::find(shownOn.begin(), shownOn.end(), sf->output) == shownOn.end())
                    shownOn.push_back(sf->output);
                if (s.lockShownOnAllOutputs())
                    s.lockShown();
            });
            sf->destroy.connect(&ls->events.destroy, [this, sf](void *) {
                // not freed here, in its own callback: the next new surface or the lock's
                // destroy does that
                sf->map.disconnect();
                sf->commit.disconnect();
                sf->destroy.disconnect();
                wlr_scene_node_destroy(&sf->tree->node);
                std::erase(shownOn, sf->output);
                sf->gone = true;
            });
            surfaces.push_back(std::move(e));
            s.setKeyboardFocus(ls->surface);
        });
        unlock.connect(&l->events.unlock, [this](void *) {
            s.locked = false;
            wlr_log(WLR_INFO, "lock: unlocked");
            if (s.screenIdle)
                s.screenIdle->unlocked();
            if (s.logind)
                s.logind->setLockedHint(false);
            for (Output *o : s.outputs)
                if (o->lockBlank) {
                    wlr_scene_node_destroy(&o->lockBlank->node);
                    o->lockBlank = nullptr;
                }
            // the lock surfaces stay until the lock screen destroys them:
            // no longer shown and no longer under the pointer
            for (auto &sf : surfaces)
                if (!sf->gone)
                    wlr_scene_node_set_enabled(&sf->tree->node, false);
            s.revertFocus();
            // the cursor back: the arrow, and to what is under it (a
            // program sets its own when the pointer enters it)
            s.endLockedCursor();
            s.setCursorImage("default");
            s.processCursorMotion(s.nowMsec(), false);
        });
        destroy.connect(&l->events.destroy, [this](void *) {
            // a crashed locker keeps the screen locked (blanked) on purpose;
            // the next key or click starts a new one (Server::lockScreen)
            if (s.locked)
                wlr_log(WLR_ERROR, "lock: the lock screen is gone without unlocking: staying locked");
            surfaces.clear();
            s.m_lock.reset();
        });
        s.locked = true;
        s.m_lockStartMs = 0;
        wlr_log(WLR_INFO, "lock: locked");
        if (s.screenIdle)
            s.screenIdle->lockChanged();
        if (s.logind)
            s.logind->setLockedHint(true);
        s.hideMenus();
        s.endGrab(true);
        float black[4] = {0, 0, 0, 1};
        for (Output *o : s.outputs) {
            if (!o->lockBlank)
                o->lockBlank = wlr_scene_rect_create(s.lockTree, o->box.width, o->box.height, black);
            wlr_scene_node_set_position(&o->lockBlank->node, o->box.x, o->box.y);
            wlr_scene_node_lower_to_bottom(&o->lockBlank->node);
        }
        wlr_seat_keyboard_notify_clear_focus(s.seat);
        // the pointer leaves the session's programs; the cursor goes until
        // the mouse moves
        s.endLockedCursor();
        s.processCursorMotion(s.nowMsec(), false);
        wlr_session_lock_v1_send_locked(l);
    }
};

// --- construction --------------------------------------------------------------------------

Server::Server() { g_server = this; }

// the compose table for the locale the session runs in, like GTK and
// terminals use for dead keys; C.UTF-8 (en_US.UTF-8's table) without one
xkb_compose_table *Server::composeTable() {
    if (m_composeLoaded)
        return m_composeTable;
    m_composeLoaded = true;
    const char *loc = nullptr;
    for (const char *v : {"LC_ALL", "LC_CTYPE", "LANG"})
        if ((loc = getenv(v)) && *loc)
            break;
    if (!loc || !*loc)
        loc = "C";
    xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (!ctx)
        return nullptr;
    m_composeTable = xkb_compose_table_new_from_locale(ctx, loc, XKB_COMPOSE_COMPILE_NO_FLAGS);
    if (!m_composeTable)
        m_composeTable = xkb_compose_table_new_from_locale(ctx, "C.UTF-8", XKB_COMPOSE_COMPILE_NO_FLAGS);
    xkb_context_unref(ctx); // the table keeps what it needs
    wlr_log(WLR_INFO, "compose (dead keys) for text dialogs: %s", m_composeTable ? loc : "none");
    return m_composeTable;
}

Server::~Server() {
    // the session's D-Bus/systemd environment must not keep pointing at our
    // display once we are gone (the next session may be X11)
    updateActivationEnvironment(false);
    // wlroots asserts that no listener is attached to an object's signals
    // when the object is destroyed, so the order below matters.
    if (m_testKeyboard) {
        wlr_keyboard_finish(m_testKeyboard); // its destroy: out of `keyboards`
        delete m_testKeyboard;
        m_testKeyboard = nullptr;
    }
    screenIdle.reset(); // its timer and listeners on idle-inhibit
    clipboard.reset();  // its listeners on the seat, its own selection source
    if (m_tooltipIdle)
        wl_event_source_remove(m_tooltipIdle);
    tooltip.reset();    // its timer and scene node
    stopBindingRepeat();
    if (m_bindingRepeat.timer)
        wl_event_source_remove(m_bindingRepeat.timer);
    processes.reset(); // first: no answer comes to what follows any more
    children.reset();
    audio.reset();
    mpris.reset(); // its session bus connection
    brightness.reset();
    levelOsd.reset(); // its timer and scene node
    volumeSlider.reset();
    m_tabGhost.reset(); // the dragged tab (StartTabbing): its node, before the scene
    reapXembed(true); // the X11 tray helper: its icons back to the root window
    if (m_xembedTimer)
        wl_event_source_remove(m_xembedTimer);
    m_xembedTimer = nullptr;
    logind.reset();     // its system bus connection (and the sleep inhibitor)
    tray.reset();       // its D-Bus connection (and menu callbacks)
    if (m_clockTimer)
        wl_event_source_remove(m_clockTimer);
    if (m_hiddenFrameTimer)
        wl_event_source_remove(m_hiddenFrameTimer);
    if (m_trial.timer)
        wl_event_source_remove(m_trial.timer);
    if (m_autoRaiseTimer)
        wl_event_source_remove(m_autoRaiseTimer);
    if (m_lockCursorTimer)
        wl_event_source_remove(m_lockCursorTimer);
    for (auto *src : m_signalSources)
        wl_event_source_remove(src);
    m_signalSources.clear();
    ipc.reset();
    keyboardGrab = nullptr;
    endGrab(true);
    hideMenus();

    // 1. clients go away; their windows, layer surfaces and popups clean up
    //    through their own destroy handlers
    if (display)
        wl_display_destroy_clients(display);
    // after the clients: their surfaces and buffers tell it as they go
    m_sync.reset(); // its listeners on buffers
    m_lock.reset();

    // 2. our objects that own event sources (timers) or listeners on wlroots
    //    objects, while the event loop still exists
    rootMenu.reset();
    windowMenu.reset();
    workspaceMenu.reset();
    clientMenu.reset();
    customMenu.reset();
    modeTrialMenu.reset();
    trayMenu.reset();
    m_oneShotCommands.clear();
    keys.reset();
    dialog.reset();
    if (m_composeTable)
        xkb_compose_table_unref(m_composeTable);
    toolbar.reset();
    slit.reset();
    background.reset();
    remember.reset();
    outputMgmt.reset();
    foreignToplevels.reset();
    keyboards.clear();

    // 3. the server's own listeners
    for (Listener *l : {&m_newOutput, &m_layoutChange, &m_newInput, &m_newXdgToplevel, &m_newXdgPopup,
                        &m_newLayerSurface, &m_newXdgDecoration, &m_newKdeDecoration, &m_xwlReady,
                        &m_xwlNewSurface, &m_cursorMotion, &m_cursorMotionAbs, &m_cursorButton,
                        &m_cursorAxis, &m_cursorFrame, &m_requestCursor, &m_requestSetSelection,
                        &m_requestSetPrimary, &m_requestStartDrag, &m_startDrag, &m_activationRequest, &m_systemBell,
                        &m_newConstraint, &m_inhibitCreate, &m_newLock, &m_newVirtualKeyboard,
                        &m_newVirtualPointer, &m_cursorShapeRequest, &m_outputPowerSetMode,
                        &m_backendDestroy, &m_xCursorCommit, &m_xCursorDestroy, &m_newSurface,
                        &m_setToplevelIcon})
        l->disconnect();

    // 4. wlroots objects; outputs and input devices are destroyed with the
    //    backend and remove themselves through their destroy listeners
    //    (Output's destructor calls back into the server, so the pointers
    //    are cleared as soon as an object is gone)
    if (xwayland) {
        wlr_xwayland_destroy(xwayland);
        xwayland = nullptr;
    }
    if (cursor) {
        wlr_cursor_destroy(cursor);
        cursor = nullptr;
    }
    if (xcursorMgr) {
        wlr_xcursor_manager_destroy(xcursorMgr);
        xcursorMgr = nullptr;
    }
    if (backend) {
        wlr_backend_destroy(backend);
        backend = nullptr;
    }
    if (display)
        wl_display_destroy(display);
    if (scene)
        wlr_scene_node_destroy(&scene->tree.node);
    g_server = nullptr;
}

// Picks a renderer the way wlroots does (GLES2 by default, Vulkan or pixman
// with WLR_RENDERER) and works on any GPU driver with DRM/KMS support. If the
// hardware renderer or its buffer allocator cannot be created (broken or
// missing GPU driver, VM without 3D acceleration) and the user did not ask
// for a specific renderer, fall back to software rendering instead of
// refusing to start.
// session.renderer in init-wayland: auto (default), gles2, vulkan or pixman.
// The renderer is created before the configuration is loaded, so read just
// this setting here.
std::string Server::configuredRendererSetting() const {
    Config c;
    c.load(rcPath());
    std::string v = toLower(trim(c.str("session.renderer", "auto")));
    return v == "gles2" || v == "vulkan" || v == "pixman" ? v : "auto";
}

std::string Server::rcPath() const {
    std::string dir = opts.configDir.empty() ? expandPath("~/.fluxbox") : expandPath(opts.configDir);
    return opts.rcFile.empty() ? dir + "/init" : expandPath(opts.rcFile);
}

bool Server::tryRenderer(const char *name) {
    // wlr_renderer_autocreate reads WLR_RENDERER; set it only for the call
    // so programs started from the session are not affected
    if (name)
        setenv("WLR_RENDERER", name, 1);
    renderer = wlr_renderer_autocreate(backend);
    if (name)
        unsetenv("WLR_RENDERER");
    if (renderer)
        allocator = wlr_allocator_autocreate(backend, renderer);
    if (renderer && allocator)
        return true;
    if (allocator)
        wlr_allocator_destroy(allocator);
    if (renderer)
        wlr_renderer_destroy(renderer);
    allocator = nullptr;
    renderer = nullptr;
    return false;
}

// The renderer: WLR_RENDERER if set (it must work), else session.renderer
// from init-wayland (if it does not work: the automatic choice), else
// wlroots' automatic choice (GLES2 on any GPU driver with DRM/KMS support).
// If no hardware renderer or buffer allocator works (broken or missing GPU
// driver, VM without 3D acceleration) fall back to software rendering
// instead of refusing to start.
bool Server::createRenderer() {
    std::string env = getenv("WLR_RENDERER") ? getenv("WLR_RENDERER") : "";
    if (!env.empty()) {
        // the environment wins, and must work (a test or a user's choice)
        std::string requested = env;
        unsetenv("WLR_RENDERER");
        if (tryRenderer(requested.c_str())) {
            rendererName = wlr_renderer_is_pixman(renderer) ? "pixman" : requested;
            setenv("WLR_RENDERER", requested.c_str(), 1);
            wlr_log(WLR_INFO, "using the %s renderer (WLR_RENDERER)", rendererName.c_str());
            return true;
        }
        setenv("WLR_RENDERER", requested.c_str(), 1);
        wlr_log(WLR_ERROR, "the renderer requested with WLR_RENDERER=%s could not be created; "
                           "unset WLR_RENDERER to let fluxbox-wayland choose", requested.c_str());
        return false;
    }
    std::string setting = configuredRendererSetting();
    if (setting != "auto") {
        if (tryRenderer(setting.c_str())) {
            rendererName = setting;
            wlr_log(WLR_INFO, "using the %s renderer (session.renderer)", rendererName.c_str());
            return true;
        }
        wlr_log(WLR_ERROR, "the renderer %s from session.renderer could not be created, using the "
                           "automatic choice", setting.c_str());
    }
    if (tryRenderer(nullptr)) {
        // wlroots tries GLES2 first, then Vulkan, then pixman
        rendererName = wlr_renderer_is_pixman(renderer) ? "pixman" : "gles2";
        wlr_log(WLR_INFO, "using %s rendering", rendererName == "pixman" ? "software (pixman)" : "hardware accelerated");
        return true;
    }
    wlr_log(WLR_ERROR, "hardware rendering is not available, falling back to software "
                       "rendering; check the GPU driver installation");
    if (!tryRenderer("pixman")) {
        wlr_log(WLR_ERROR, "failed to create the software renderer");
        return false;
    }
    rendererName = "pixman";
    wlr_log(WLR_INFO, "using software (pixman) rendering");
    return true;
}

bool Server::init(const Options &o) {
    opts = o;
    display = wl_display_create();
    // libwayland disconnects a client whose buffer of events it has not read
    // yet is full (4096 bytes by default since 1.23): GIMP busy loading its
    // plug-ins was thrown out ("Data too big for buffer") while the pointer
    // moved over it. A busy program gets room (as in sway).
#if WAYLAND_VERSION_MAJOR > 1 || (WAYLAND_VERSION_MAJOR == 1 && WAYLAND_VERSION_MINOR >= 23)
    wl_display_set_default_max_buffer_size(display, 1024 * 1024);
#endif
    loop = wl_display_get_event_loop(display);

    backend = wlr_backend_autocreate(loop, &session);
    if (!backend) {
        wlr_log(WLR_ERROR, "failed to create wlroots backend");
        return false;
    }
    if (!createRenderer())
        return false;
    wlr_renderer_init_wl_shm(renderer, display);

    compositor = wlr_compositor_create(display, 6, renderer);
    // A surface that is not shown on any output (e.g. Firefox' helper
    // surface outside its window) gets no output frames, so a frame
    // callback it asks for would never come: schedule a frame, the output
    // frame handler then calls back such surfaces of visible windows.
    m_sync = std::make_unique<SyncBuffers>(*this);
    if (const char *t = getenv("FBWL_TEST_OUTPUT_VRR"); t && *t == '1')
        testOutputVrr = true;
    m_newSurface.connect(&compositor->events.new_surface, [this](void *d) {
        struct Watch {
            Server *server;
            wlr_surface *surface;
            Listener commit, destroy;
        };
        auto *w = new Watch{this, static_cast<wlr_surface *>(d), {}, {}};
        w->commit.connect(&w->surface->events.commit, [w](void *) {
            Server *s = w->server;
            wlr_surface *surf = w->surface;
            // every commit's explicit sync release point, whatever shows it
            s->m_sync->commit(surf);
            // A surface that is not in the scene at all: without a role yet
            // (Firefox draws its restored windows' content into one before
            // it makes it a subsurface) or the icon of a drag that ended
            // (Firefox draws its drag icon once more after a drop on
            // itself): call it back (below), wlroots does not.
            bool outside = !surf->role || (surf->role->name && !strcmp(surf->role->name, "wl_data_device-icon") &&
                                           !s->m_dragIconSurfaces.count(surf));
            if (outside)
                s->m_outsideSurfaces.insert(surf);
            else
                s->m_outsideSurfaces.erase(surf);
            if (wl_list_empty(&w->surface->current.frame_callback_list) || !wl_list_empty(&w->surface->current_outputs))
                return;
            // at the refresh rate, like a shown surface
            if (s->m_hiddenFramePending)
                return;
            if (!s->m_hiddenFrameTimer)
                s->m_hiddenFrameTimer = wl_event_loop_add_timer(s->loop, [](void *d) -> int {
                    auto *srv = static_cast<Server *>(d);
                    srv->m_hiddenFramePending = false;
                    timespec now;
                    clock_gettime(CLOCK_MONOTONIC, &now);
                    srv->hiddenSurfacesFrameDone(nullptr, &now);
                    return 0;
                }, s);
            s->m_hiddenFramePending = true;
            int mhz = 0;
            for (Output *o : s->outputs)
                mhz = std::max(mhz, o->wlr->refresh);
            int ms = mhz > 0 ? std::max(1, 1000000 / mhz) : 16;
            wl_event_source_timer_update(s->m_hiddenFrameTimer, ms);
        });
        w->destroy.connect(&w->surface->events.destroy, [w](void *) {
            w->server->m_sync->surfaceGone(w->surface);
            w->server->m_outsideSurfaces.erase(w->surface);
            w->server->m_dragIconSurfaces.erase(w->surface);
            delete w;
        });
    });
    wlr_subcompositor_create(display);
    wlr_data_device_manager_create(display);
    outputLayout = wlr_output_layout_create(display);

    scene = wlr_scene_create();
    sceneLayout = wlr_scene_attach_output_layout(scene, outputLayout);
    if (wlr_renderer_get_texture_formats(renderer, WLR_BUFFER_CAP_DMABUF)) {
        wlr_linux_dmabuf_v1 *dmabuf = wlr_linux_dmabuf_v1_create_with_renderer(display, 5, renderer);
        wlr_scene_set_linux_dmabuf_v1(scene, dmabuf);
    }

    // scene trees, bottom to top
    bgTree = wlr_scene_tree_create(&scene->tree);
    layerTree[0] = wlr_scene_tree_create(&scene->tree); // background
    layerTree[1] = wlr_scene_tree_create(&scene->tree); // bottom
    for (Layer l : {Layer::Desktop, Layer::Bottom, Layer::Normal, Layer::Top, Layer::Dock})
        winTree[static_cast<int>(l)] = wlr_scene_tree_create(&scene->tree);
    layerTree[2] = wlr_scene_tree_create(&scene->tree); // top
    winTree[static_cast<int>(Layer::AboveDock)] = wlr_scene_tree_create(&scene->tree);
    unmanagedTree = wlr_scene_tree_create(&scene->tree);
    layerTree[3] = wlr_scene_tree_create(&scene->tree); // overlay
    menuTree = wlr_scene_tree_create(&scene->tree);
    osdTree = wlr_scene_tree_create(&scene->tree);
    dragTree = wlr_scene_tree_create(&scene->tree);
    lockTree = wlr_scene_tree_create(&scene->tree);
    stagingTree = wlr_scene_tree_create(&scene->tree);
    wlr_scene_node_set_enabled(&stagingTree->node, false);
    toolbarTree = winTree[static_cast<int>(Layer::Dock)];

    initProtocols();
    initInput();

    m_newOutput.connect(&backend->events.new_output,
                        [this](void *d) { onNewOutput(static_cast<wlr_output *>(d)); });
    m_layoutChange.connect(&outputLayout->events.change, [this](void *) { outputLayoutChanged(); });

    // what the toolbar's tools use (the volume tool follows the volume as
    // soon as the toolbar is made in loadConfig); none of them needs the
    // settings to be made (the level reads the style when it is shown)
    processes = std::make_unique<ProcessRunner>(loop);
    children = std::make_unique<ChildReaper>(loop);
    audio = std::make_unique<Audio>(*this);
    audio->changed = [this] {
        if (toolbar)
            toolbar->volumeChanged();
        for (Menu *m = openMenu(); m; m = m->openSubmenu)
            m->render(); // a volume menu's number and ticks
        if (volumeSlider)
            volumeSlider->update();
    };
    audio->follow(); // at once: the first volume key works
    mpris = std::make_unique<Mpris>(*this);
    brightness = std::make_unique<Brightness>(*this);
    levelOsd = std::make_unique<LevelOsd>(*this);
    volumeSlider = std::make_unique<VolumeSlider>(*this);
    loadConfig();
    m_appliedScale = scaleSettingText(); // the outputs get it (or their own) when they come
    // FBWL_TEST_KEYBOARD=1: a keyboard of the seat that no program sends
    // (headless has none; after the seat and the settings; tests: _testkey CODE press|release)
    if (const char *t = getenv("FBWL_TEST_KEYBOARD"); t && *t == '1') {
        static const wlr_keyboard_impl impl = {.name = "fbwl-test-keyboard", .led_update = nullptr};
        m_testKeyboard = new wlr_keyboard{};
        wlr_keyboard_init(m_testKeyboard, &impl, "fbwl-test-keyboard");
        onNewInput(&m_testKeyboard->base);
    }
    clipboard = std::make_unique<Clipboard>(*this); // needs the seat and the settings
    tooltip = std::make_unique<Tooltip>(*this);

    const char *sock = wl_display_add_socket_auto(display);
    if (!sock) {
        wlr_log(WLR_ERROR, "cannot create wayland socket");
        return false;
    }
    socketName = sock;

    if (!opts.noXwayland)
        initXwayland();

    if (!wlr_backend_start(backend)) {
        wlr_log(WLR_ERROR, "failed to start backend");
        return false;
    }
    setenv("WAYLAND_DISPLAY", socketName.c_str(), 1);
    setenv("XDG_CURRENT_DESKTOP", "fluxbox", 0);
    setenv("XDG_SESSION_TYPE", "wayland", 1);
    setenv("XDG_SESSION_DESKTOP", "fluxbox", 0);
    // Versions from 5363936 to 91fc891 exported this; it stays in the
    // systemd user environment and GDM gives it to the next session.
    // Firefox started with server side decorations froze at startup on
    // NVIDIA (explicit sync), so drop that value (see also
    // updateActivationEnvironment).
    if (const char *moz = getenv("MOZ_GTK_TITLEBAR_DECORATION"); moz && strcmp(moz, "system") == 0)
        unsetenv("MOZ_GTK_TITLEBAR_DECORATION");

    // fluxbox-remote socket
    ipc = std::make_unique<Ipc>(*this);
    const char *rt = getenv("XDG_RUNTIME_DIR");
    std::string ipc_path = std::string(rt ? rt : "/tmp") + "/fluxbox-wayland." + socketName + ".sock";
    if (ipc->start(ipc_path))
        setenv("FLUXBOX_SOCKET", ipc_path.c_str(), 1);

    // signals: like fluxbox, HUP restarts and USR1/USR2 reload the config
    auto addSignal = [this](int sig, int (*fn)(int, void *)) {
        m_signalSources.push_back(wl_event_loop_add_signal(loop, sig, fn, this));
    };
    addSignal(SIGTERM, [](int, void *d) -> int { static_cast<Server *>(d)->quit(); return 0; });
    addSignal(SIGINT, [](int, void *d) -> int { static_cast<Server *>(d)->quit(); return 0; });
    addSignal(SIGHUP, [](int, void *d) -> int { static_cast<Server *>(d)->restart(); return 0; });
    addSignal(SIGUSR1, [](int, void *d) -> int { static_cast<Server *>(d)->reconfigure(); return 0; });
    addSignal(SIGUSR2, [](int, void *d) -> int { static_cast<Server *>(d)->reconfigure(); return 0; });
    signal(SIGPIPE, SIG_IGN);

    m_clockTimer = wl_event_loop_add_timer(loop, [](void *d) -> int {
        auto *s = static_cast<Server *>(d);
        if (s->toolbar)
            s->toolbar->updateEachSecond();
        wl_event_source_timer_update(s->m_clockTimer, 1000 - static_cast<int>(s->nowMsec() % 1000));
        return 0;
    }, this);
    wl_event_source_timer_update(m_clockTimer, 1000);

    wlr_log(WLR_INFO, "fluxbox-wayland %s running on WAYLAND_DISPLAY=%s", FBWL_VERSION, socketName.c_str());
    updateActivationEnvironment(true);
    runStartup();
    return true;
}

void Server::initProtocols() {
    xdgShell = wlr_xdg_shell_create(display, 5);
    // a dialog of another program (portals, Flatpak) names its parent with
    // xdg-foreign (wlroots sets it as the toplevel's parent), and says it is
    // modal with xdg-dialog (Client::isModal)
    if (wlr_xdg_foreign_registry *reg = wlr_xdg_foreign_registry_create(display)) {
        wlr_xdg_foreign_v1_create(display, reg);
        wlr_xdg_foreign_v2_create(display, reg);
    }
    wlr_xdg_wm_dialog_v1_create(display, 1);
    m_newXdgToplevel.connect(&xdgShell->events.new_toplevel,
                             [this](void *d) { onNewXdgToplevel(static_cast<wlr_xdg_toplevel *>(d)); });
    m_newXdgPopup.connect(&xdgShell->events.new_popup,
                          [this](void *d) { onNewXdgPopup(static_cast<wlr_xdg_popup *>(d)); });

    initWindowIcons();

    layerShell = wlr_layer_shell_v1_create(display, 4);
    m_newLayerSurface.connect(&layerShell->events.new_surface,
                              [this](void *d) { onNewLayerSurface(static_cast<wlr_layer_surface_v1 *>(d)); });

    xdgDecoMgr = wlr_xdg_decoration_manager_v1_create(display);
    m_newXdgDecoration.connect(&xdgDecoMgr->events.new_toplevel_decoration, [this](void *d) {
        auto *deco = static_cast<wlr_xdg_toplevel_decoration_v1 *>(d);
        Client *c = static_cast<Client *>(deco->toplevel->base->surface->data);
        setXdgDecoration(c, deco);
    });
    kdeDecoMgr = wlr_server_decoration_manager_create(display);
    wlr_server_decoration_manager_set_default_mode(kdeDecoMgr, WLR_SERVER_DECORATION_MANAGER_MODE_SERVER);

    wlr_export_dmabuf_manager_v1_create(display);
    wlr_screencopy_manager_v1_create(display);
    wlr_ext_image_copy_capture_manager_v1_create(display, 1);
    wlr_ext_output_image_capture_source_manager_v1_create(display, 1);
    wlr_data_control_manager_v1_create(display);
    wlr_ext_data_control_manager_v1_create(display, 1);
    wlr_primary_selection_v1_device_manager_create(display);
    wlr_viewporter_create(display);
    wlr_presentation_create(display, backend, 2);
    wlr_single_pixel_buffer_manager_v1_create(display);
    wlr_fractional_scale_manager_v1_create(display, 1);
    wlr_xdg_output_manager_v1_create(display, outputLayout);
    wlr_alpha_modifier_v1_create(display);
    tearingControl = wlr_tearing_control_manager_v1_create(display, 1);
    contentTypes = wlr_content_type_manager_v1_create(display, 1);
    wlr_scene_set_gamma_control_manager_v1(scene, wlr_gamma_control_manager_v1_create(display));
    createColorManager();

    // Explicit synchronization (linux-drm-syncobj-v1). Needed by the NVIDIA
    // driver to avoid flicker and stutter, also used by Mesa drivers and
    // XWayland. Only offered when both the renderer and the backend support
    // timelines; the scene graph then honours the clients' sync points.
    if (renderer->features.timeline && backend->features.timeline) {
        int drm_fd = wlr_renderer_get_drm_fd(renderer);
        if (drm_fd >= 0 && wlr_linux_drm_syncobj_manager_v1_create(display, 1, drm_fd))
            wlr_log(WLR_INFO, "explicit sync (linux-drm-syncobj-v1) enabled");
        else
            wlr_log(WLR_INFO, "explicit sync not available: could not create the syncobj manager");
    } else {
        wlr_log(WLR_INFO, "explicit sync not available with this renderer/backend");
    }

    xdgActivation = wlr_xdg_activation_v1_create(display);
    m_activationRequest.connect(&xdgActivation->events.request_activate, [this](void *d) {
        auto *ev = static_cast<wlr_xdg_activation_v1_request_activate_event *>(d);
        Client *c = ev->surface ? static_cast<Client *>(ev->surface->data) : nullptr;
        if (!c || !c->window)
            return;
        if (wlr_xdg_surface_try_from_wlr_surface(ev->surface) == nullptr)
            return;
        Window *w = c->window;
        // wlroots checked the serial of a token with a seat (input of a
        // focused program): that may give the focus; without, it only
        // wants attention (like sway)
        if (!ev->token || !ev->token->seat) {
            if (w != focused)
                w->setUrgent(true);
            return;
        }
        // a window on another workspace (a link opened from a terminal while
        // Firefox is on another one) wants attention: no jump there
        if (!w->onWorkspace(currentWorkspace)) {
            w->setUrgent(true);
            return;
        }
        requestFocus(w, c);
    });
    // a program's bell (foot, GTK): its window wants attention
    systemBell = wlr_xdg_system_bell_v1_create(display, 1);
    m_systemBell.connect(&systemBell->events.ring, [this](void *d) {
        auto *ev = static_cast<wlr_xdg_system_bell_v1_ring_event *>(d);
        Client *c = ev->surface ? static_cast<Client *>(ev->surface->data) : nullptr;
        if (c && c->window && c->window != focused && wlr_xdg_surface_try_from_wlr_surface(ev->surface))
            c->window->setUrgent(true);
        // session.bellCommand (a sound, e.g. paplay ...), for every bell, at
        // most every 200 ms (a program ringing in a loop)
        std::string cmd = trim(config.str("session.bellCommand", ""));
        uint32_t now = nowMsec();
        if (!cmd.empty() && (!m_bellRung || uint32_t(now - m_lastBellMs) >= 200u)) {
            m_bellRung = true;
            m_lastBellMs = now;
            spawn(cmd);
        }
    });

    cursorShape = wlr_cursor_shape_manager_v1_create(display, 1);
    m_cursorShapeRequest.connect(&cursorShape->events.request_set_shape, [this](void *d) {
        auto *ev = static_cast<wlr_cursor_shape_manager_v1_request_set_shape_event *>(d);
        // locked: the cursor is ours (Server::showLockedCursor)
        if (grabActive() || locked || ev->seat_client != seat->pointer_state.focused_client)
            return;
        dropX11Cursor();
        wlr_cursor_set_xcursor(cursor, xcursorMgr, wlr_cursor_shape_v1_name(ev->shape));
        cursorShows = wlr_cursor_shape_v1_name(ev->shape);
    });

    idleNotifier = wlr_idle_notifier_v1_create(display);
    idleInhibit = wlr_idle_inhibit_v1_create(display);
    screenIdle = std::make_unique<ScreenIdle>(*this);
    logind = std::make_unique<Logind>(*this);
    pointerConstraints = wlr_pointer_constraints_v1_create(display);
    relativePointer = wlr_relative_pointer_manager_v1_create(display);
    pointerGestures = wlr_pointer_gestures_v1_create(display);
    shortcutsInhibit = wlr_keyboard_shortcuts_inhibit_v1_create(display);

    virtualKeyboard = wlr_virtual_keyboard_manager_v1_create(display);
    m_newVirtualKeyboard.connect(&virtualKeyboard->events.new_virtual_keyboard, [this](void *d) {
        auto *vk = static_cast<wlr_virtual_keyboard_v1 *>(d);
        onNewInput(&vk->keyboard.base);
    });
    virtualPointer = wlr_virtual_pointer_manager_v1_create(display);
    m_newVirtualPointer.connect(&virtualPointer->events.new_virtual_pointer, [this](void *d) {
        auto *ev = static_cast<wlr_virtual_pointer_v1_new_pointer_event *>(d);
        onNewInput(&ev->new_pointer->pointer.base);
    });

    outputPower = wlr_output_power_manager_v1_create(display);
    m_outputPowerSetMode.connect(&outputPower->events.set_mode, [this](void *d) {
        auto *ev = static_cast<wlr_output_power_v1_set_mode_event *>(d);
        wlr_output_state st;
        wlr_output_state_init(&st);
        wlr_output_state_set_enabled(&st, ev->mode == ZWLR_OUTPUT_POWER_V1_MODE_ON);
        wlr_output_commit_state(ev->output, &st);
        wlr_output_state_finish(&st);
    });

    lockManager = wlr_session_lock_manager_v1_create(display);
    m_newLock.connect(&lockManager->events.new_lock,
                      [this](void *d) { onNewSessionLock(static_cast<wlr_session_lock_v1 *>(d)); });

    outputMgmt = std::make_unique<OutputManagement>(*this);
    foreignToplevels = std::make_unique<ForeignToplevelManager>(*this);
}

std::string Server::lockCommand() const { return config.str("session.lockCommand", "swaylock -f"); }

void Server::lockScreen(const std::string &why) {
    if (locked && m_lock)
        return; // a lock screen has the session
    uint32_t now = nowMsec();
    if (m_lockStartMs && now - m_lockStartMs < 5000)
        return; // one is starting
    std::string cmd = lockCommand();
    if (trim(cmd).empty()) {
        wlr_log(WLR_ERROR, "lock (%s): session.lockCommand is empty", why.c_str());
        return;
    }
    wlr_log(WLR_INFO, "lock (%s): %s", why.c_str(), cmd.c_str());
    m_lockStartMs = now ? now : 1;
    ++lockStarts;
    spawn(cmd);
}

bool Server::lockShownOnAllOutputs() const {
    if (!locked || !m_lock)
        return false;
    for (Output *o : outputs)
        if (o->wlr->enabled && std::find(m_lock->shownOn.begin(), m_lock->shownOn.end(), o->wlr) == m_lock->shownOn.end())
            return false;
    return true;
}

void Server::lockShown() {
    if (logind)
        logind->lockShown();
}

void Server::onNewSessionLock(wlr_session_lock_v1 *lock) {
    if (m_lock && locked) {
        wlr_session_lock_v1_destroy(lock);
        return;
    }
    m_lock = std::make_unique<SessionLock>(*this, lock);
}

void Server::initXwayland() {
    xwayland = wlr_xwayland_create(display, compositor, true);
    if (!xwayland) {
        wlr_log(WLR_ERROR, "XWayland not available, X11 applications will not work");
        return;
    }
    // XWayland takes the screen size from xdg-output, which gives the
    // scaled (logical) size. Without it XWayland uses the outputs' real
    // modes: X11 sees the real resolution and we convert coordinates (see
    // xScale). At scale 1 both are the same.
    wl_display_set_global_filter(display, [](const wl_client *client, const wl_global *global, void *d) -> bool {
        auto *s = static_cast<Server *>(d);
        if (s->xwayland && s->xwayland->server && client == s->xwayland->server->client)
            return strcmp(wl_global_get_interface(global)->name, "zxdg_output_manager_v1") != 0;
        return true;
    }, this);
    m_xwlReady.connect(&xwayland->events.ready, [this](void *) {
        wlr_log(WLR_INFO, "XWayland ready: its window manager is connected");
        startXembed(); // X11 programs' tray icons into the tray
        wlr_xwayland_set_seat(xwayland, seat);
        initX11Icons();
        loadXresources();
        if (wlr_xcursor *xc = wlr_xcursor_manager_get_xcursor(xcursorMgr, "default", static_cast<float>(xScale))) {
            wlr_xcursor_image *img = xc->images[0];
            wlr_xwayland_set_cursor(xwayland, wlr_xcursor_image_get_buffer(img), static_cast<int32_t>(img->hotspot_x),
                                    static_cast<int32_t>(img->hotspot_y));
        }
    });
    m_xwlNewSurface.connect(&xwayland->events.new_surface, [this](void *d) {
        onNewXwaylandSurface(static_cast<wlr_xwayland_surface *>(d));
    });
    xDisplayName = xwayland->display_name ? xwayland->display_name : "";
    setenv("DISPLAY", xDisplayName.c_str(), 1);
    wlr_log(WLR_INFO, "XWayland will use X11 DISPLAY=%s", xDisplayName.c_str());
}

void Server::onNewXdgToplevel(wlr_xdg_toplevel *t) { createXdgClient(*this, t); }

void Server::onNewXdgPopup(wlr_xdg_popup *p) {
    // layer surface popups are handled by LayerSurface
    if (!p->parent)
        return;
    if (wlr_layer_surface_v1_try_from_wlr_surface(p->parent))
        return;
    wlr_xdg_surface *parent = wlr_xdg_surface_try_from_wlr_surface(p->parent);
    wlr_scene_tree *parent_tree = parent ? static_cast<wlr_scene_tree *>(parent->data) : nullptr;
    createXdgPopup(*this, p, parent_tree);
}

void Server::onNewXwaylandSurface(wlr_xwayland_surface *xs) { createXwaylandClient(*this, xs); }

void Server::onNewLayerSurface(wlr_layer_surface_v1 *ls) { new LayerSurface(*this, ls); }

void Server::onNewOutput(wlr_output *o) {
    outputs.push_back(new Output(*this, o));
    updateRenderScale();
    outputLayoutChanged();
}

// --- config -----------------------------------------------------------------------------

std::string Server::fluxboxDir() const { return config.fluxboxDir(); }

void Server::loadConfig() {
    windowIconsReconfigured();
    std::string rc = rcPath();
    if (!config.load(rc))
        wlr_log(WLR_INFO, "no init file at %s, using defaults", rc.c_str());

    std::string fm = toLower(config.scr("focusModel", "ClickFocus"));
    focusModel = fm == "mousefocus" || fm == "sloppyfocus" ? FocusModel::Mouse
               : fm == "strictmousefocus" ? FocusModel::StrictMouse : FocusModel::Click;
    std::string tfm = toLower(config.scr("tabFocusModel", "ClickToTabFocus"));
    mouseTabFocus = tfm == "sloppytabfocus" || tfm == "mousetabfocus";
    workspaceCount = std::clamp(config.scrInt("workspaces", 4), 1, 64);
    allowTearing = config.scrBool("allowTearing", false);
    workspaceNames = config.workspaceNames();
    if (currentWorkspace >= workspaceCount)
        currentWorkspace = workspaceCount - 1;
    // fewer workspaces now (Reconfigure, Restart): the windows of the ones
    // gone go to the last one, like in fluxbox
    for (Window *w : windows)
        if (w->workspace >= workspaceCount) {
            w->workspace = workspaceCount - 1;
            w->updateVisibility();
        }

    if (!theme.load(config.styleFile(), config.styleOverlay()))
        wlr_log(WLR_INFO, "style %s could not be loaded, using the default style",
                config.styleFile().c_str());

    keys = std::make_unique<Keys>(*this);
    keys->load(config.keyFile());

    remember = std::make_unique<Remember>(*this);
    remember->load(config.appsFile());

    // a Configuration menu toggle reconfigures: keep that menu open (as
    // fluxbox does) and rebuild the menus once it is closed
    if (openMenu())
        m_menusStale = true;
    else
        rebuildMenus();
    if (screenIdle)
        screenIdle->reconfigure(); // screenOff, screenOffFullscreen, lockAfter
    if (logind)
        logind->reconfigure();     // lockBeforeSleep
    if (clipboard)
        clipboard->reconfigure();  // session.clipboard.*
    if (tooltip)
        tooltip->reconfigure();    // tooltipDelay
    applyInputSettings();          // session.keyboard.*, session.pointer.*, session.touchpad.*

    if (!toolbar)
        toolbar = std::make_unique<Toolbar>(*this);
    else
        toolbar->reconfigure();
    if (!opts.noSlit) {
        if (!slit)
            slit = std::make_unique<Slit>(*this);
        else
            slit->reconfigure();
    }
    // the system tray, when the toolbar shows it (fluxbox' default tools do)
    if (!tray && toLower(config.scr("toolbar.tools", "systemtray")).find("systemtray") != std::string::npos)
        tray = std::make_unique<Tray>(*this);

    if (!background)
        background = std::make_unique<Background>(*this);
}

// The X11 tray (XEmbed icons of Wine, old Java, Tk, GTK2 programs) as
// StatusNotifierItems in our tray: fluxbox-wayland-xembed, next to us (a
// build directory) or where the package puts it. Not without a tray, nor
// with FBWL_XEMBED=0; it leaves the X11 tray to another program that has it.
void Server::startXembed() {
    if (!tray || m_xembedPid > 0)
        return;
    if (const char *e = getenv("FBWL_XEMBED"); e && !strcmp(e, "0"))
        return;
    std::string path;
    char self[4096];
    ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
    if (n > 0) {
        self[n] = 0;
        std::string p = dirName(self) + "/fluxbox-wayland-xembed";
        if (access(p.c_str(), X_OK) == 0)
            path = p;
    }
    if (path.empty() && access(FBWL_LIBEXECDIR "/fluxbox-wayland-xembed", X_OK) == 0)
        path = FBWL_LIBEXECDIR "/fluxbox-wayland-xembed";
    if (path.empty()) {
        wlr_log(WLR_INFO, "fluxbox-wayland-xembed not found: no tray icons of X11 programs");
        return;
    }
    pid_t pid = spawnProgram({path});
    if (pid < 0) {
        wlr_log_errno(WLR_ERROR, "could not start %s", path.c_str());
        return;
    }
    m_xembedPid = pid;
    wlr_log(WLR_INFO, "started %s (pid %d)", path.c_str(), pid);
    // it ends by itself when another program has the X11 tray: reaped then
    if (!m_xembedTimer)
        m_xembedTimer = wl_event_loop_add_timer(loop, [](void *d) -> int {
            auto *s = static_cast<Server *>(d);
            s->reapXembed(false);
            if (s->m_xembedPid > 0)
                wl_event_source_timer_update(s->m_xembedTimer, 5000);
            return 0;
        }, this);
    wl_event_source_timer_update(m_xembedTimer, 5000);
}

void Server::reapXembed(bool wait) {
    if (m_xembedPid <= 0)
        return;
    if (wait)
        kill(m_xembedPid, SIGTERM);
    int status = 0;
    pid_t r = waitpid(m_xembedPid, &status, wait ? 0 : WNOHANG);
    if (r == m_xembedPid) {
        if (!wait)
            wlr_log(WLR_INFO, "fluxbox-wayland-xembed ended (status %d)", WIFEXITED(status) ? WEXITSTATUS(status) : -1);
        m_xembedPid = 0;
    }
}

void Server::rebuildMenus() {
    hideMenus();
    std::vector<std::string> rootFiles, winFiles;
    rootMenu = buildMenuFromFile(*this, config.menuFile(), &rootFiles);
    windowMenu = buildWindowMenu(*this, config.windowMenuFile(), &winFiles);
    workspaceMenu = buildWorkspaceMenu(*this);
    // what they were read from, also when the file is not there (made later)
    m_menuStamps.clear();
    std::vector<std::string> all = {config.menuFile(), config.windowMenuFile()};
    all.insert(all.end(), rootFiles.begin(), rootFiles.end());
    all.insert(all.end(), winFiles.begin(), winFiles.end());
    for (const std::string &f : all)
        if (std::find_if(m_menuStamps.begin(), m_menuStamps.end(), [&](const auto &p) { return p.first == f; }) ==
            m_menuStamps.end())
            m_menuStamps.push_back({f, fileStamp(f)});
}

bool Server::menuFilesChanged() const {
    for (const auto &[f, stamp] : m_menuStamps)
        if (fileStamp(f) != stamp)
            return true;
    return false;
}

void Server::runStartup() {
    runRootCommand();
    for (const auto &cmd : remember->startupCommands())
        spawn(cmd);
    std::string script = fluxboxDir() + "/startup-wayland";
    if (access(script.c_str(), X_OK) == 0)
        spawn("'" + script + "'");
    else if (fileExists(script))
        spawn("sh '" + script + "'");
    if (!opts.startupCmd.empty())
        spawn(opts.startupCmd);
}

void Server::runRootCommand() {
    // background: fbsetbg/feh lines are understood, anything else is run
    std::string root = config.scr("rootCommand");
    if (!root.empty()) {
        if (!background->handleCommand(root, false))
            spawn(root);
        else if (background->foundNoPictures())
            background->restoreLast(); // e.g. a random folder without pictures
    } else {
        background->restoreLast();
    }
    background->render();
}

bool Server::scaleSetting(double &s) const {
    const char *env = getenv("FBWL_SCALE");
    std::string v = trim(env && *env ? env : config.scr("scale", ""));
    if (v.empty() || iequals(v, "auto"))
        return false;
    double d = atof(v.c_str());
    if (!(d > 0))
        return false; // not a number: as without one
    s = std::clamp(d, 0.5, 4.0);
    return true;
}

double Server::scaleFor(const wlr_output *o, int widthPx, int heightPx) const {
    double s;
    // the monitor's own (output.<name>.scale: a number or auto) first
    std::string own = trim(outputSetting(o->name ? o->name : "", "scale"));
    bool ownAuto = iequals(own, "auto");
    if (!own.empty() && !ownAuto) {
        double d = atof(own.c_str());
        if (d > 0)
            return std::clamp(d, 0.5, 4.0);
    }
    if (!ownAuto && scaleSetting(s))
        return s;
    // a laptop's own panel is looked at from closer
    std::string name = o->name ? o->name : "";
    bool internal = startsWithI(name, "eDP") || startsWithI(name, "LVDS") || startsWithI(name, "DSI");
    int mmW = o->phys_width, mmH = o->phys_height;
    // FBWL_TEST_OUTPUT_MM=WxH: a size for outputs that have none (the
    // tests' headless outputs)
    if (mmW <= 0 || mmH <= 0)
        if (const char *t = getenv("FBWL_TEST_OUTPUT_MM"); t && sscanf(t, "%dx%d", &mmW, &mmH) != 2)
            mmW = mmH = 0;
    return autoScale(widthPx, heightPx, mmW, mmH, internal);
}

std::string Server::scaleSettingText() const {
    double s;
    std::string out = "auto";
    if (scaleSetting(s)) {
        char buf[32];
        snprintf(buf, sizeof buf, "%g", s);
        out = buf;
    }
    // and each monitor's own
    for (Output *o : outputs)
        out += "|" + o->name() + "=" + trim(outputSetting(o->name(), "scale"));
    return out;
}

std::string Server::outputId(const wlr_output *o) {
    std::string model = o->model ? trim(o->model) : "", serial = o->serial ? trim(o->serial) : "";
    // FBWL_TEST_OUTPUT_MODEL: a model for outputs that tell none (the
    // tests' headless ones), the port as their serial
    if (model.empty() || model == "headless")
        if (const char *t = getenv("FBWL_TEST_OUTPUT_MODEL"); t && *t) {
            model = t;
            serial = o->name ? o->name : "";
        }
    if (model.empty() || model == "headless")
        return {};
    // a setting's name has no spaces: _ instead
    std::string id = serial.empty() ? model : model + " " + serial;
    for (char &c : id)
        if (c == ' ' || c == '\t' || c == ':')
            c = '_';
    return id;
}

std::vector<std::string> Server::outputNames(const std::string &port) const {
    // the most specific first: the monitor on this port, the monitor, the port
    std::vector<std::string> names;
    auto it = m_outputIds.find(port);
    if (it != m_outputIds.end() && !it->second.empty()) {
        names.push_back(it->second + "@" + port);
        names.push_back(it->second);
    }
    names.push_back(port);
    return names;
}

std::string Server::outputSetting(const std::string &name, const std::string &key) const {
    for (const std::string &n : outputNames(name)) {
        std::string v = config.scr("output." + n + "." + key, "");
        if (!trim(v).empty())
            return v;
    }
    return {};
}

std::string Server::outputKeyName(const std::string &port) const {
    // the most specific name that has settings already, else the port
    for (const std::string &n : outputNames(port))
        for (const char *k : {"mode", "scale", "position", "transform", "adaptiveSync"})
            if (!trim(config.scr("output." + n + "." + k, "")).empty())
                return n;
    return port;
}

std::string Server::outputSettingsText(const std::string &name) const {
    std::string t;
    for (const char *k : {"mode", "position", "transform", "adaptiveSync", "hdr"})
        t += std::string(k) + "=" + trim(outputSetting(name, k)) + ";";
    return t;
}

void Server::applyOutputSettings(Output *o, bool changedOnly) {
    std::string name = o->name(), sig = outputSettingsText(name);
    if (changedOnly && m_appliedOutput[name] == sig)
        return;
    bool first = m_appliedOutput.find(name) == m_appliedOutput.end();
    std::string before = first ? std::string() : m_appliedOutput[name];
    m_appliedOutput[name] = sig;
    auto changed = [&](const char *k) {
        std::string want = std::string(k) + "=" + trim(outputSetting(name, k)) + ";";
        return first || before.find(want) == std::string::npos;
    };
    // the mode (at the start the output chose it already)
    if (!first && changed("mode")) {
        ModeSetting want;
        std::string m = trim(outputSetting(name, "mode"));
        if (m.empty()) {
            // no mode set any more: the one it would get at the start (the
            // preferred resolution at its highest rate, or FBWL_OUTPUT_MODE)
            std::vector<ModeInfo> infos = o->modeInfos(nullptr);
            const char *pe = getenv("FBWL_OUTPUT_MODE");
            for (size_t idx : modeCandidates(infos, parseModePolicy(pe ? pe : "highest")))
                if (o->applyMode(infos[idx]))
                    break;
        } else if (parseModeSetting(m, want)) {
            std::vector<ModeInfo> infos = o->modeInfos(nullptr);
            int idx = infos.empty() ? -2 : findMode(infos, want);
            ModeInfo mi{want.width, want.height, want.refresh ? want.refresh : 60000, false};
            if (idx >= 0)
                mi = infos[idx];
            if (idx == -1 || !o->applyMode(mi))
                wlr_log(WLR_ERROR, "%s: mode %s not usable", name.c_str(), m.c_str());
        }
    }
    // adaptive sync: switched in the monitor's next frame (Output::commitFrame)
    if (changed("adaptiveSync")) {
        std::string v = trim(outputSetting(name, "adaptiveSync"));
        if (!parseAdaptiveSyncMode(v))
            wlr_log(WLR_ERROR, "%s: adaptiveSync %s: false, true, fullscreen or auto", name.c_str(), v.c_str());
        o->adaptiveSyncSettingChanged();
    }
    // HDR: tested, then committed (the swapchain anew)
    if (changed("hdr")) {
        std::string v = trim(outputSetting(name, "hdr"));
        if (!parseHdrSetting(v))
            wlr_log(WLR_ERROR, "%s: hdr %s: true or false", name.c_str(), v.c_str());
        o->applyHdr(hdrWanted(name));
    }
    // the transform: tested
    wlr_output_state st;
    wlr_output_state_init(&st);
    bool any = false;
    int t = WL_OUTPUT_TRANSFORM_NORMAL;
    std::string ts = trim(outputSetting(name, "transform"));
    if (!ts.empty() && !parseTransform(ts, t))
        wlr_log(WLR_ERROR, "%s: transform %s: normal, 90, 180, 270, flipped, flipped-90, ...", name.c_str(), ts.c_str());
    if (changed("transform") && static_cast<int>(o->wlr->transform) != t) {
        wlr_output_state_set_transform(&st, static_cast<wl_output_transform>(t));
        any = true;
    }
    if (any && !wlr_output_commit_state(o->wlr, &st))
        wlr_log(WLR_ERROR, "%s: could not set transform %s", name.c_str(), transformName(t).c_str());
    wlr_output_state_finish(&st);
    // the place in the layout: given, else automatic
    if (changed("position")) {
        int x, y;
        std::string ps = trim(outputSetting(name, "position"));
        if (parsePosition(ps, x, y))
            wlr_output_layout_add(outputLayout, o->wlr, x, y);
        else if (!first)
            wlr_output_layout_add_auto(outputLayout, o->wlr);
        if (!ps.empty() && !parsePosition(ps, x, y))
            wlr_log(WLR_ERROR, "%s: position %s: X,Y", name.c_str(), ps.c_str());
    }
    if (!first)
        outputLayoutChanged();
}

void Server::setOutputScaleSetting(const std::string &port, const std::string &value) {
    std::string key = trim(outputSetting(port, "scale")).empty()
                          ? std::string("session.screen0.scale")
                          : "session.screen0.output." + outputKeyName(port) + ".scale";
    if (!config.setWayland(key, value))
        wlr_log(WLR_ERROR, "could not write %s", config.waylandPath().c_str());
    applyScales();
}

bool Server::hdrWanted(const std::string &port) const {
    return parseHdrSetting(outputSetting(port, "hdr")).value_or(false);
}

void Server::setHdrSetting(const std::string &port, bool on) {
    std::string key = "session.screen0.output." + outputKeyName(port) + ".hdr";
    if (!config.setWayland(key, on ? "true" : "false"))
        wlr_log(WLR_ERROR, "could not write %s", config.waylandPath().c_str());
    m_appliedOutput[port] = outputSettingsText(port); // applied here: Reconfigure leaves it
    if (Output *o = outputByName(port))
        o->applyHdr(on);
}

AdaptiveSyncMode Server::adaptiveSyncMode(const std::string &port) const {
    return parseAdaptiveSyncMode(outputSetting(port, "adaptiveSync")).value_or(AdaptiveSyncMode::Fullscreen);
}

bool Server::fullscreenShownOn(const Output *o, bool gameOnly) const {
    for (Window *w : windows) {
        if (!w->fullscreen || !w->isVisible() || outputForWindow(w) != o)
            continue;
        if (!gameOnly || std::string(contentType(w->active())) == "game")
            return true;
    }
    return false;
}

// color-management-v1: a program says how its pictures are encoded (an HDR
// video in PQ, a game in BT.2020), the scene converts them for the monitor
// (an HDR one, #4, shows them as HDR) and tells each program what each
// monitor prefers (mpv tone maps an HDR video itself for an SDR one). The
// renderer converts only with input color transforms (Vulkan): with
// another one programs are not told of it and draw in SDR as before.
void Server::createColorManager() {
    if (!renderer->features.input_color_transform) {
        wlr_log(WLR_INFO, "color management for programs (color-management-v1): needs the Vulkan renderer");
        return;
    }
    size_t ntf = 0, nprim = 0;
    wp_color_manager_v1_transfer_function *tfs = wlr_color_manager_v1_transfer_function_list_from_renderer(renderer, &ntf);
    wp_color_manager_v1_primaries *prims = wlr_color_manager_v1_primaries_list_from_renderer(renderer, &nprim);
    const wp_color_manager_v1_render_intent intents[] = {WP_COLOR_MANAGER_V1_RENDER_INTENT_PERCEPTUAL};
    wlr_color_manager_v1_options opt{};
    opt.features.parametric = true;                      // descriptions from parameters
    opt.features.set_mastering_display_primaries = true; // HDR10 metadata
    opt.render_intents = intents;
    opt.render_intents_len = 1;
    opt.transfer_functions = tfs;
    opt.transfer_functions_len = ntf;
    opt.primaries = prims;
    opt.primaries_len = nprim;
    colorManager = wlr_color_manager_v1_create(display, 2, &opt);
    free(tfs);
    free(prims);
    if (!colorManager) {
        wlr_log(WLR_ERROR, "color management for programs (color-management-v1) could not be set up");
        return;
    }
    wlr_scene_set_color_manager_v1(scene, colorManager);
    wlr_log(WLR_INFO, "color management for programs (color-management-v1): %zu transfer functions, %zu primaries",
            ntf, nprim);
}

const char *Server::contentType(const Client *c) const {
    // the apps file's [ContentType] wins (a Steam game through XWayland
    // says nothing)
    if (c && c->window && !c->window->contentTypeRule.empty())
        return c->window->contentTypeRule.c_str();
    wlr_surface *s = c ? c->surface() : nullptr;
    if (!s || !contentTypes)
        return "none";
    switch (wlr_surface_get_content_type_v1(contentTypes, s)) {
    case WP_CONTENT_TYPE_V1_TYPE_PHOTO: return "photo";
    case WP_CONTENT_TYPE_V1_TYPE_VIDEO: return "video";
    case WP_CONTENT_TYPE_V1_TYPE_GAME: return "game";
    default: return "none";
    }
}

std::string Server::tearingHint(const Client *c) const {
    wlr_surface *s = c ? c->surface() : nullptr;
    if (!s || !tearingControl)
        return "vsync";
    return wlr_tearing_control_manager_v1_surface_hint_from_surface(tearingControl, s) ==
                   WP_TEARING_CONTROL_V1_PRESENTATION_HINT_ASYNC
               ? "async"
               : "vsync";
}

Client *Server::tearingClient(const Output *o) const {
    if (!allowTearing || !focused || !focused->fullscreen || !focused->isVisible() || outputForWindow(focused) != o)
        return nullptr;
    Client *c = focused->active();
    return tearingHint(c) == "async" ? c : nullptr;
}

AdaptiveSyncPlan Server::adaptiveSyncPlan(const Output *o) const {
    AdaptiveSyncMode m = o->adaptiveSyncModeCached();
    bool own = (m == AdaptiveSyncMode::Fullscreen && fullscreenShownOn(o)) ||
               (m == AdaptiveSyncMode::Auto && fullscreenShownOn(o, true));
    return fbwl::adaptiveSyncPlan(m, own);
}

void Server::setAdaptiveSyncSetting(const std::string &port, AdaptiveSyncMode m) {
    std::string key = "session.screen0.output." + outputKeyName(port) + ".adaptiveSync";
    if (!config.setWayland(key, adaptiveSyncSettingValue(m)))
        wlr_log(WLR_ERROR, "could not write %s", config.waylandPath().c_str());
    m_appliedOutput[port] = outputSettingsText(port); // applied here: Reconfigure leaves it
    if (Output *o = outputByName(port))
        o->adaptiveSyncSettingChanged();
}

void Server::saveOutputState(Output *o) {
    std::string base = "session.screen0.output." + outputKeyName(o->name()) + ".";
    auto put = [&](const char *k, const std::string &v) {
        if (!config.setWayland(base + k, v))
            wlr_log(WLR_ERROR, "could not write %s", config.waylandPath().c_str());
    };
    if (o->wlr->current_mode)
        put("mode", formatModeSetting({o->wlr->current_mode->width, o->wlr->current_mode->height,
                                       o->wlr->current_mode->refresh, false}));
    char buf[32];
    snprintf(buf, sizeof buf, "%g", o->wlr->scale);
    put("scale", buf);
    wlr_box box;
    wlr_output_layout_get_box(outputLayout, o->wlr, &box);
    put("position", std::to_string(box.x) + "," + std::to_string(box.y));
    put("transform", transformName(o->wlr->transform));
    // adaptive sync only when wlr-randr changed it (it stays on with the
    // setting fullscreen: writing true would lose the steady desktop)
    bool vrr = o->wlr->adaptive_sync_status == WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED;
    if (vrr != adaptiveSyncPlan(o).enabled) {
        put("adaptiveSync", vrr ? "true" : "false");
        o->adaptiveSyncSettingChanged();
    }
    // what is applied now: Reconfigure leaves it
    m_appliedOutput[o->name()] = outputSettingsText(o->name());
    m_appliedScale = scaleSettingText();
}

void Server::applyScales() {
    m_appliedScale = scaleSettingText();
    bool changed = false;
    for (Output *o : outputs) {
        double s = scaleFor(o->wlr, o->wlr->width, o->wlr->height);
        if (std::abs(o->wlr->scale - s) < 0.001)
            continue;
        changed = true;
        wlr_output_state st;
        wlr_output_state_init(&st);
        wlr_output_state_set_scale(&st, static_cast<float>(s));
        if (!wlr_output_commit_state(o->wlr, &st))
            wlr_log(WLR_ERROR, "%s: could not set scale %.2f", o->wlr->name, s);
        else
            wlr_log(WLR_INFO, "%s: scale %.2f", o->wlr->name, s);
        wlr_output_state_finish(&st);
    }
    if (changed)
        outputLayoutChanged();
}

void Server::setScale(double s) {
    m_appliedScale = scaleSettingText();
    for (Output *o : outputs) {
        if (std::abs(o->wlr->scale - s) < 0.001)
            continue;
        wlr_output_state st;
        wlr_output_state_init(&st);
        wlr_output_state_set_scale(&st, static_cast<float>(s));
        if (!wlr_output_commit_state(o->wlr, &st))
            wlr_log(WLR_ERROR, "%s: could not set scale %.2f", o->wlr->name, s);
        wlr_output_state_finish(&st);
    }
    outputLayoutChanged();
}

void Server::showTrayMenu(std::unique_ptr<Menu> m, int x, int y) {
    // the reply to an asynchronous call: not inside an item of the old menu
    hideMenus();
    trayMenu = std::move(m);
    showMenu(trayMenu.get(), x, y);
}

Output *Server::outputByName(const std::string &name) const {
    for (Output *o : outputs)
        if (iequals(o->name(), name))
            return o;
    return nullptr;
}

bool Server::tryOutputMode(Output *o, const ModeInfo &m) {
    if (!o)
        return false;
    if (m_trial.output)
        endModeTrial(false); // one at a time: the earlier one is reverted
    ModeInfo prev = o->currentMode();
    if (!o->applyMode(m)) {
        wlr_log(WLR_ERROR, "%s: the monitor cannot use %s", o->name().c_str(), describeMode(m).c_str());
        return false;
    }
    outputLayoutChanged();
    m_trial.output = o;
    m_trial.previous = prev;
    m_trial.mode = o->currentMode();
    m_trial.secondsLeft = 15;
    if (!m_trial.timer)
        m_trial.timer = wl_event_loop_add_timer(loop, [](void *d) -> int {
            auto *s = static_cast<Server *>(d);
            if (!s->m_trial.output)
                return 0;
            if (--s->m_trial.secondsLeft <= 0) {
                s->endModeTrial(false);
                return 0;
            }
            s->updateModeTrialMenu();
            wl_event_source_timer_update(s->m_trial.timer, 1000);
            return 0;
        }, this);
    wl_event_source_timer_update(m_trial.timer, 1000);
    // the question, in the middle of that monitor
    if (!modeTrialMenu)
        modeTrialMenu = std::make_unique<Menu>(*this, "Keep this display mode?");
    Menu &menu = *modeTrialMenu;
    menu.clear();
    menu.addAction("Keep", [](Server &s, CmdContext &) { s.endModeTrial(true); });
    menu.addAction("Revert", [](Server &s, CmdContext &) { s.endModeTrial(false); });
    updateModeTrialMenu();
    showMenu(&menu, o->box.x + o->box.width / 2 - 120, o->box.y + o->box.height / 2 - 40);
    return true;
}

void Server::updateModeTrialMenu() {
    if (!modeTrialMenu || modeTrialMenu->items.size() < 2)
        return;
    modeTrialMenu->items[0]->label = "Keep " + describeMode(m_trial.mode);
    modeTrialMenu->items[1]->label = "Revert (" + std::to_string(m_trial.secondsLeft) + " s)";
    if (modeTrialMenu->visible())
        modeTrialMenu->render();
}

void Server::endModeTrial(bool keep) {
    Output *o = m_trial.output;
    if (!o)
        return;
    m_trial.output = nullptr;
    if (m_trial.timer)
        wl_event_source_timer_update(m_trial.timer, 0);
    // not destroyed: we may be in an action of one of its items
    if (modeTrialMenu && modeTrialMenu->visible())
        hideMenus();
    if (keep) {
        std::string key = "session.screen0.output." + outputKeyName(o->name()) + ".mode";
        if (!config.setWayland(key, formatModeSetting(m_trial.mode)))
            wlr_log(WLR_ERROR, "could not write %s", config.waylandPath().c_str());
        return;
    }
    if (!o->applyMode(m_trial.previous))
        wlr_log(WLR_ERROR, "%s: could not go back to %s", o->name().c_str(), describeMode(m_trial.previous).c_str());
    outputLayoutChanged();
}

void Server::outputGone(Output *o) {
    if (screenIdle)
        screenIdle->outputGone(o);
    if (m_trial.output == o) {
        m_trial.output = nullptr;
        if (m_trial.timer)
            wl_event_source_timer_update(m_trial.timer, 0);
        if (modeTrialMenu && modeTrialMenu->visible())
            hideMenus();
    }
}

void Server::loadXresources() {
    // like an X session: the user's resources, then the DPI for the scale
    // (96 per layout pixel; at scale 1 a DPI from ~/.Xresources stays)
    if (!xwayland || !xwayland->server || xDisplayName.empty())
        return;
    std::string cmd = "export DISPLAY='" + xDisplayName + "'; command -v xrdb >/dev/null || exit 0; "
                      "[ -r \"$HOME/.Xresources\" ] && xrdb -merge \"$HOME/.Xresources\"; ";
    if (std::abs(xScale - 1.0) > 0.01) {
        char buf[160];
        snprintf(buf, sizeof buf, "printf 'Xft.dpi: %d\\nXcursor.size: %d\\n' | xrdb -merge",
                 static_cast<int>(std::lround(96 * xScale)), static_cast<int>(std::lround(24 * xScale)));
        cmd += buf;
    }
    spawn(cmd);
}

void Server::closeDialog() {
    if (!dialog)
        return;
    dialog->stop();
    // not now: a dialog closes itself from its own key handling
    TextDialog *d = dialog.release();
    wl_event_loop_add_idle(loop, [](void *p) { delete static_cast<TextDialog *>(p); }, d);
}

void Server::reconfigure() {
    // deferred: the command that asked for it may be owned by a menu or a
    // key binding that is about to be replaced
    wl_event_loop_add_idle(loop, [](void *d) { static_cast<Server *>(d)->reloadEverything(false); }, this);
}

void Server::softRestart() {
    wlr_log(WLR_INFO, "restart: reading everything again, the applications keep running");
    wl_event_loop_add_idle(loop, [](void *d) { static_cast<Server *>(d)->reloadEverything(true); }, this);
}

// Reconfigure: init, init-wayland, the style, keys, menus, apps file,
// toolbar, slit, workspaces. A restart also runs rootCommand again (a new
// random wallpaper), like fluxbox does when it starts; not the startup
// script, the applications are still running. Windows keep their place,
// size, workspace, layer, tabs and state; the apps file applies to the
// windows opened from now on.
void Server::reloadEverything(bool restart) {
    stopBindingRepeat(); // the keys are read again: its command goes
    if (restart)
        hideMenus(); // a fresh start has none open
    loadConfig();
    // the scale setting changed in init-wayland (or removed: each monitor
    // its own); otherwise the scales stay, also ones set with wlr-randr
    if (scaleSettingText() != m_appliedScale)
        applyScales();
    // a monitor's mode, place, transform, adaptive sync changed
    for (Output *o : outputs)
        applyOutputSettings(o, true);
    if (restart)
        clearImageCache(); // pixmaps of the style and icons read again
    for (Window *w : windows)
        w->updateFrame();
    arrangeOutputs();
    if (restart)
        runRootCommand();
    else
        background->render();
    if (toolbar)
        toolbar->update();
    if (restart)
        wlr_log(WLR_INFO, "restart: done, %zu windows kept", windows.size());
    ++reloads;
}

void Server::reloadStyle() {
    wl_event_loop_add_idle(loop, [](void *d) {
        auto *s = static_cast<Server *>(d);
        s->theme.load(s->config.styleFile(), s->config.styleOverlay());
        clearImageCache();
        s->scheduleRedraw();
        // a style chosen from the menu leaves it open: in the new style now
        if (Menu *m = s->openMenu())
            m->restyle();
        ++s->reloads;
    }, this);
}

void Server::setStyle(const std::string &path) {
    config.set("session.styleFile", path);
    saveRC();
    reloadStyle();
}

bool Server::roundsContent() const {
#ifdef FBWL_ROUNDED_CLIP
    return renderer && renderer->features.rounded_clip;
#else
    return false;
#endif
}

void Server::scheduleRedraw() {
    for (Window *w : windows)
        w->updateFrame();
    if (toolbar)
        toolbar->reconfigure();
    arrangeOutputs();
    if (background)
        background->render();
}

void Server::saveRC() {
    if (!config.save())
        wlr_log(WLR_ERROR, "could not write %s", config.path().c_str());
}

int Server::run() {
    wl_display_run(display);
    if (m_restart) {
        // tear down first so the new instance can take over the session
        std::vector<std::string> args = opts.argv;
        std::string cmd = m_restartCmd;
        return cmd.empty() ? 100 : 101; // main() re-execs
    }
    return m_exitCode;
}

void Server::quit(int code) {
    m_exitCode = code;
    wl_display_terminate(display);
}

void Server::restart(const std::string &cmd_in) {
    // menus written for X11 say "Restart startfluxbox" (Debian/Ubuntu's
    // Window Managers menu): that means fluxbox, here this compositor. The
    // X11 starter itself cannot run without an X server and would end the
    // session.
    std::string cmd = cmd_in;
    size_t b = cmd.find_first_not_of(" \t");
    std::string prog = b == std::string::npos ? "" : baseName(cmd.substr(b, cmd.find_first_of(" \t", b) - b));
    if (prog == "startfluxbox" || prog == "fluxbox")
        cmd.clear();
    if (cmd.empty()) {
        // re-executing would end every Wayland client's connection: do
        // what a fluxbox restart does inside the running compositor
        softRestart();
        return;
    }
    m_restart = true;
    m_restartCmd = cmd;
    setenv("FBWL_RESTART_CMD", cmd.c_str(), 1);
    wl_display_terminate(display);
}

// --- windows / focus ---------------------------------------------------------------------

void Server::addWindow(Window *w) {
    windows.push_back(w);
    // apply state requested by the apps file or the client
    Layer l = w->layer;
    w->setLayer(l);
    if (w->shaded) {
        w->shaded = false;
        w->setShaded(true);
    }
    bool min = w->minimized;
    w->minimized = false;
    w->updateVisibility();
    w->setAlpha(w->focusAlpha, w->unfocusAlpha);
    if (foreignToplevels)
        foreignToplevels->add(w);
    if (min) {
        w->iconify();
    } else if (w->onWorkspace(currentWorkspace)) {
        // fluxbox: focusNewWindows, or Gain; not with Refuse; then if the
        // focused window lets it (FluxboxWindow::focusRequestFromClient)
        bool focus_new = config.scrBool("focusNewWindows", true) || w->isTransient() || !focused;
        if (w->focusNewWindow >= 0) // apps [FocusNewWindow]
            focus_new = w->focusNewWindow == 1;
        if (w->focusProtection & FocusProtect::Gain)
            focus_new = true;
        if (w->focusProtection & FocusProtect::Refuse)
            focus_new = false;
        if (focus_new && focusRequestAllowed(w)) {
            focusWindow(w, true);
        } else {
            w->raise();
            if (focus_new)
                w->setUrgent(true); // it wanted the focus
        }
    }
    if (focused != w && w->active() && w->active()->wantsAttention())
        w->setUrgent(true);
    if (toolbar)
        toolbar->update();
    pointerFocusUpdate();
}

void Server::removeWindow(Window *w) {
    windows.erase(std::remove(windows.begin(), windows.end(), w), windows.end());
    focusOrder.remove(w);
    if (m_grab.win == w)
        endGrab(true);
    if (m_autoRaiseTarget == w)
        m_autoRaiseTarget = nullptr;
    if (m_lastClick.win == w)
        m_lastClick.win = nullptr;
    for (Menu *m : {rootMenu.get(), windowMenu.get(), workspaceMenu.get(), clientMenu.get(), customMenu.get(),
                    modeTrialMenu.get(), trayMenu.get()})
        if (m && m->visible() && m->targetWindow == w)
            hideMenus();
    if (foreignToplevels)
        foreignToplevels->remove(w);
    if (focused == w) {
        focused = nullptr;
        revertFocus();
    }
    if (toolbar)
        toolbar->update();
}

void Server::setKeyboardFocus(wlr_surface *surface) {
    if (!surface) {
        wlr_seat_keyboard_notify_clear_focus(seat);
        return;
    }
    if (seat->keyboard_state.focused_surface == surface)
        return;
    if (wlr_keyboard *kb = wlr_seat_get_keyboard(seat)) {
        // Tell the new focus which keys are held, but not those whose press
        // a binding took: their release is swallowed too (onKey), so the
        // client would see them held forever. Alt+Tab to Steam left Tab
        // "held"; X11 repeated it and Steam kept moving its focus through
        // the page (it scrolled down and up by itself until Tab was pressed).
        std::vector<uint32_t> held;
        for (size_t i = 0; i < kb->num_keycodes; ++i) {
            uint32_t x = kb->keycodes[i] + 8; // X keycodes, as in onKey
            if (x != m_keyInBinding && std::find(m_consumedKeys.begin(), m_consumedKeys.end(), x) == m_consumedKeys.end())
                held.push_back(kb->keycodes[i]);
        }
        wlr_seat_keyboard_notify_enter(seat, surface, held.data(), held.size(), &kb->modifiers);
    } else
        wlr_seat_keyboard_notify_enter(seat, surface, nullptr, 0, nullptr);

    // pointer constraints follow keyboard focus
    if (pointerConstraints) {
        wlr_pointer_constraint_v1 *c =
            wlr_pointer_constraints_v1_constraint_for_surface(pointerConstraints, surface, seat);
        if (c)
            wlr_pointer_constraint_v1_send_activated(c);
    }
}

static Window *rootOf(Window *w) {
    for (int i = 0; w && i < 16; ++i) {
        Window *p = w->transientParent();
        if (!p || p == w)
            break;
        w = p;
    }
    return w;
}

bool Server::focusRequestAllowed(Window *w) const {
    if (!w)
        return false;
    if (w->focusProtection & FocusProtect::Deny)
        return false;
    Window *cur = focused;
    if (!cur || cur == w || rootOf(cur) == rootOf(w))
        return true;
    if (cur->focusProtection & FocusProtect::Lock)
        return false;
    int delay = config.scrInt("noFocusWhileTypingDelay", 0);
    if (delay > 0 && m_typed && uint32_t(nowMsec() - m_lastKeyPressMs) < uint32_t(delay))
        return false;
    return true;
}

void Server::requestFocus(Window *w, Client *c) {
    if (!w)
        return;
    if (!focusRequestAllowed(w)) {
        wlr_log(WLR_DEBUG, "focus request of '%s' refused: it wants attention", w->title().c_str());
        w->setUrgent(true);
        return;
    }
    if (c)
        w->activateClient(c);
    if (w->minimized)
        w->deiconify(true);
    else {
        if (!w->onWorkspace(currentWorkspace))
            setWorkspace(w->workspace);
        focusWindow(w, true);
    }
}

void Server::focusWindow(Window *w, bool raise) {
    if (locked)
        return;
    if (!w) {
        unfocus();
        return;
    }
    if (std::find(windows.begin(), windows.end(), w) == windows.end())
        return;
    // a window with a modal dialog: the dialog gets the focus (raising the
    // parent raises its dialogs too); a dialog of the dialog in turn
    for (int depth = 0; depth < 8; ++depth) {
        Window *m = w->modalChild();
        if (!m || !m->onWorkspace(currentWorkspace))
            break;
        if (raise)
            w->raise();
        w = m;
    }
    if (raise)
        w->raise();
    if (focused != w) {
        Window *old = focused;
        FBWL_TRACE(Focus, "focus: \"%s\" (before: %s%s%s)", w->title().c_str(), old ? "\"" : "",
                   old ? old->title().c_str() : "none", old ? "\"" : "");
        focused = w;
        if (old)
            old->setFocused(false);
        w->setFocused(true); // activates the active tab
        m_activatedClient = w->active();
        keyboardLayoutFocused(w); // layoutPerWindow
        if (old && toolbar)
            toolbar->update();
        if (foreignToplevels) {
            if (old)
                foreignToplevels->update(old);
            foreignToplevels->update(w);
        }
    }
    if (!m_cycling) {
        focusOrder.remove(w);
        focusOrder.push_front(w);
    }
    // an exclusive layer surface (e.g. a launcher) keeps the keyboard
    if (focusedLayer && focusedLayer->exclusiveKeyboard())
        return;
    focusedLayer = nullptr;
    if (Client *c = w->active()) {
        if (c->surface())
            setKeyboardFocus(c->surface());
        // Activate only when the focused client really changes: activating
        // an X11 window sends it WM_TAKE_FOCUS every time (even when it is
        // focused already), and toolkits like Chromium/CEF (Steam) answer
        // with a new activation request, an endless focus/restack loop.
        if (c != m_activatedClient) {
            for (Client *o : w->clients)
                o->setActivated(o == c);
            m_activatedClient = c;
        }
    }
    if (toolbar)
        toolbar->update();
}

void Server::focusLayer(LayerSurface *l) {
    if (locked || !l)
        return;
    focusedLayer = l;
    setKeyboardFocus(l->layer->surface);
}

void Server::unfocus() {
    m_activatedClient = nullptr;
    if (focused) {
        Window *old = focused;
        focused = nullptr;
        old->setFocused(false);
        if (foreignToplevels)
            foreignToplevels->update(old);
    }
    if (!(focusedLayer && focusedLayer->exclusiveKeyboard()))
        wlr_seat_keyboard_notify_clear_focus(seat);
    if (toolbar)
        toolbar->update();
}

void Server::revertFocus() {
    if (locked)
        return;
    if (focusedLayer && focusedLayer->mapped && focusedLayer->wantsKeyboard()) {
        setKeyboardFocus(focusedLayer->layer->surface);
        return;
    }
    focusedLayer = nullptr;
    // fluxbox' focusSameHead (Focus Model > Keep Head): only a window on the
    // monitor with the pointer, else none; not while the focused window is
    // moved (to another monitor perhaps)
    Output *head = config.scrBool("focusSameHead", false) && !(m_grab.mode == Grab::Move && m_grab.win == focused)
                       ? cursorOutput()
                       : nullptr;
    auto onHead = [&](const Window *w) { return !head || outputForWindow(w) == head; };
    for (Window *w : focusOrder) {
        if (w == focused)
            continue;
        if (w->isVisible() && !w->focusHidden && onHead(w)) {
            focusWindow(w, false);
            return;
        }
    }
    if (focused && focused->isVisible() && onHead(focused)) {
        focusWindow(focused, false);
        return;
    }
    unfocus();
}

void Server::raiseWindow(Window *w) {
    if (w)
        w->raise();
}

void Server::lowerWindow(Window *w) {
    if (w)
        w->lower();
}

void Server::restack() {
    for (Window *w : windows)
        if (w->transientParent())
            wlr_scene_node_raise_to_top(&w->tree->node);
}

namespace {
NodeTag *tagFor(wlr_scene_node *node) {
    while (node) {
        if (node->data)
            return static_cast<NodeTag *>(node->data);
        node = node->parent ? &node->parent->node : nullptr;
    }
    return nullptr;
}
} // namespace

wlr_scene_node *Server::inputNodeAt(double lx, double ly, double *nx, double *ny) const {
    wlr_scene_node *child;
    wl_list_for_each_reverse(child, &scene->tree.children, link) {
        if (dragTree && child == &dragTree->node)
            continue;
        if (wlr_scene_node *n = wlr_scene_node_at(child, lx, ly, nx, ny))
            return n;
    }
    return nullptr;
}

Window *Server::windowAt(double lx, double ly, wlr_surface **surface, double *sx, double *sy) {
    double nx, ny;
    wlr_scene_node *node = inputNodeAt(lx, ly, &nx, &ny);
    if (surface)
        *surface = nullptr;
    if (!node)
        return nullptr;
    if (node->type == WLR_SCENE_NODE_BUFFER && surface) {
        wlr_scene_buffer *b = wlr_scene_buffer_from_node(node);
        if (wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(b)) {
            *surface = ss->surface;
            if (sx)
                *sx = nx;
            if (sy)
                *sy = ny;
        }
    }
    NodeTag *t = tagFor(node);
    if (t && t->kind == NodeTag::Window)
        return static_cast<Window *>(t->ptr);
    return nullptr;
}

std::vector<Window *> Server::stackingOrder() {
    std::vector<Window *> out;
    for (int l = 0; l < static_cast<int>(Layer::Count); ++l) {
        wlr_scene_tree *t = winTree[l];
        wlr_scene_node *n;
        wl_list_for_each_reverse(n, &t->children, link) {
            NodeTag *tag = static_cast<NodeTag *>(n->data);
            if (tag && tag->kind == NodeTag::Window) {
                Window *w = static_cast<Window *>(tag->ptr);
                if (w->isVisible())
                    out.push_back(w);
            }
        }
    }
    return out;
}

std::vector<Window *> Server::windowsOnWorkspace(int ws, bool include_min) const {
    std::vector<Window *> out;
    for (Window *w : windows)
        if (w->onWorkspace(ws) && (include_min || !w->minimized))
            out.push_back(w);
    return out;
}

void Server::cycleWindows(int dir, const std::string &options, const std::string &pattern) {
    bool st = options.find("static") != std::string::npos;
    ClientPattern pat(pattern);
    bool want_min = pattern.find("minimized") != std::string::npos || pattern.find("iconified") != std::string::npos;

    auto eligible = [&](Window *w) {
        if (w->focusHidden)
            return false;
        if (w->minimized && !want_min)
            return false;
        if (pat.empty())
            return w->onWorkspace(currentWorkspace);
        return pat.matches(w);
    };

    // While the modifiers of the binding are held, MRU cycling walks a
    // snapshot of the focus order (like fluxbox), committed on release.
    bool holding = currentModifiers() != 0 && !st;
    if (!holding || !m_cycling) {
        m_cycleList.clear();
        if (st) {
            for (Window *w : windows)
                m_cycleList.push_back(w);
        } else {
            for (Window *w : focusOrder)
                m_cycleList.push_back(w);
            for (Window *w : windows)
                if (std::find(m_cycleList.begin(), m_cycleList.end(), w) == m_cycleList.end())
                    m_cycleList.push_back(w);
        }
    }
    std::vector<Window *> list;
    for (Window *w : m_cycleList)
        if (std::find(windows.begin(), windows.end(), w) != windows.end() && eligible(w))
            list.push_back(w);
    if (list.empty())
        return;
    int n = static_cast<int>(list.size());
    int cur = -1;
    for (int i = 0; i < n; ++i)
        if (list[i] == focused)
            cur = i;
    int next = cur < 0 ? (dir > 0 ? 0 : n - 1) : ((cur + dir) % n + n) % n;
    Window *w = list[next];
    if (holding)
        m_cycling = true;
    if (w->minimized)
        w->deiconify(false);
    focusWindow(w, true);
}

void Server::endCycling() {
    if (!m_cycling)
        return;
    m_cycling = false;
    m_cycleList.clear();
    if (focused) {
        focusOrder.remove(focused);
        focusOrder.push_front(focused);
    }
}

void Server::focusDirection(int dx, int dy) {
    if (!focused)
        return;
    wlr_box fb = focused->frameBox();
    double cx = fb.x + fb.width / 2.0, cy = fb.y + fb.height / 2.0;
    Window *best = nullptr;
    double best_d = 1e18;
    for (Window *w : windows) {
        if (w == focused || !w->isVisible() || w->focusHidden)
            continue;
        wlr_box b = w->frameBox();
        double ox = b.x + b.width / 2.0, oy = b.y + b.height / 2.0;
        double vx = ox - cx, vy = oy - cy;
        double along = vx * dx + vy * dy;
        if (along <= 0)
            continue;
        double across = std::abs(vx * dy) + std::abs(vy * dx);
        double d = along + 2 * across;
        if (d < best_d) {
            best_d = d;
            best = w;
        }
    }
    if (best)
        focusWindow(best, true);
}

// --- workspaces ---------------------------------------------------------------------------------

std::string Server::workspaceName(int n) const {
    if (n >= 0 && n < static_cast<int>(workspaceNames.size()) && !trim(workspaceNames[n]).empty())
        return trim(workspaceNames[n]);
    return "Workspace " + std::to_string(n + 1);
}

void Server::setWorkspace(int n) {
    if (n < 0 || n >= workspaceCount || n == currentWorkspace)
        return;
    currentWorkspace = n;
    showingDesktop = false;
    // a window being dragged comes along (workspace warping)
    if (m_grab.mode == Grab::Move && m_grab.win)
        m_grab.win->workspace = n;
    for (Window *w : windows)
        w->updateVisibility();
    if (!focused || !focused->isVisible()) {
        Window *f = focused;
        focused = nullptr;
        if (f)
            f->setFocused(false);
        revertFocus();
    }
    if (toolbar)
        toolbar->update();
    pointerFocusUpdate();
}

void Server::nextWorkspace(int delta, bool wrap) {
    int n = currentWorkspace + delta;
    if (wrap)
        n = ((n % workspaceCount) + workspaceCount) % workspaceCount;
    else
        n = std::clamp(n, 0, workspaceCount - 1);
    setWorkspace(n);
}

void Server::workspacesChanged() {
    config.setScr("workspaces", std::to_string(workspaceCount));
    std::string names;
    for (int i = 0; i < workspaceCount; ++i)
        names += workspaceName(i) + ",";
    config.setScr("workspaceNames", names);
    if (toolbar)
        toolbar->update();
}

void Server::addWorkspace() {
    if (workspaceCount >= 64)
        return;
    ++workspaceCount;
    workspacesChanged();
}

void Server::removeLastWorkspace() {
    if (workspaceCount <= 1)
        return;
    int last = workspaceCount - 1;
    for (Window *w : windows)
        if (w->workspace == last)
            w->workspace = last - 1;
    --workspaceCount;
    if (currentWorkspace >= workspaceCount)
        setWorkspace(workspaceCount - 1);
    for (Window *w : windows)
        w->updateVisibility();
    workspacesChanged();
}

void Server::setWorkspaceName(int n, const std::string &name) {
    if (n < 0)
        return;
    if (static_cast<int>(workspaceNames.size()) <= n)
        workspaceNames.resize(n + 1);
    workspaceNames[n] = name;
    workspacesChanged();
}

void Server::sendToWorkspace(Window *w, int n, bool follow) {
    if (!w || n < 0 || n >= workspaceCount)
        return;
    if (w->sticky)
        w->sticky = false;
    w->setWorkspace(n);
    // transients follow
    for (Window *o : windows)
        if (o != w && o->transientParent() == w)
            o->setWorkspace(n);
    if (follow) {
        setWorkspace(n);
        focusWindow(w, true);
    } else if (focused == w && !w->isVisible()) {
        revertFocus();
    }
    if (toolbar)
        toolbar->update();
}

void Server::showDesktop() {
    // fluxbox: iconify all windows of the workspace, or restore them
    std::vector<Window *> visible;
    for (Window *w : windows)
        if (w->isVisible() && w->layer != Layer::Desktop && w->layer != Layer::Dock)
            visible.push_back(w);
    if (!visible.empty()) {
        m_desktopShown.clear();
        for (Window *w : visible) {
            m_desktopShown.push_back(w);
            w->iconify();
        }
    } else {
        for (Window *w : m_desktopShown)
            if (std::find(windows.begin(), windows.end(), w) != windows.end())
                w->deiconify(false);
        m_desktopShown.clear();
        revertFocus();
    }
}

// --- outputs ----------------------------------------------------------------------------

Output *Server::outputAt(double lx, double ly) const {
    wlr_output *o = wlr_output_layout_output_at(outputLayout, lx, ly);
    Output *out = o ? static_cast<Output *>(o->data) : nullptr;
    // one being set up (the layout tells about it before its box is
    // known) is no place for windows yet
    if (out && (out->box.width <= 0 || out->box.height <= 0))
        return nullptr;
    return out;
}

bool Server::haveUsableOutput() const {
    for (Output *o : outputs)
        if (o->box.width > 0 && o->box.height > 0)
            return true;
    return false;
}

Output *Server::cursorOutput() const {
    if (!cursor)
        return primaryOutput();
    Output *o = outputAt(cursor->x, cursor->y);
    return o ? o : primaryOutput();
}

std::vector<Output *> sortedOutputs(const std::list<Output *> &outs) {
    std::vector<Output *> v(outs.begin(), outs.end());
    std::sort(v.begin(), v.end(), [](Output *a, Output *b) {
        return a->box.x != b->box.x ? a->box.x < b->box.x : a->box.y < b->box.y;
    });
    return v;
}

Output *Server::primaryOutput() const {
    auto v = sortedOutputs(outputs);
    for (Output *o : v)
        if (o->wlr->enabled)
            return o;
    return v.empty() ? nullptr : v[0];
}

Output *Server::outputByIndex(int idx) const {
    auto v = sortedOutputs(outputs);
    if (idx < 0 || idx >= static_cast<int>(v.size()))
        return nullptr;
    return v[idx];
}

int Server::outputIndex(const Output *o) const {
    auto v = sortedOutputs(outputs);
    for (size_t i = 0; i < v.size(); ++i)
        if (v[i] == o)
            return static_cast<int>(i);
    return 0;
}

Output *Server::outputForWindow(const Window *w) const {
    if (!w)
        return primaryOutput();
    wlr_box b = w->frameBox();
    double cx = b.x + b.width / 2.0, cy = b.y + b.height / 2.0;
    if (Output *o = outputAt(cx, cy))
        return o;
    double nx, ny;
    wlr_output_layout_closest_point(outputLayout, nullptr, cx, cy, &nx, &ny);
    if (Output *o = outputAt(nx, ny))
        return o;
    return primaryOutput();
}

wlr_box Server::fullArea(const Output *o) const { return o ? o->box : wlr_box{0, 0, 0, 0}; }

void Server::clientGone(Client *c) {
    if (m_activatedClient == c)
        m_activatedClient = nullptr;
    // a dialog the apps file's [Parent] gave it: without a parent now
    for (Window *w : windows)
        for (Client *d : w->clients)
            if (d->ruleParent == c)
                d->ruleParent = nullptr;
    if (slit)
        slit->remove(c);
}

wlr_box Server::usableArea(const Output *o) const {
    if (!o)
        return {0, 0, 0, 0};
    wlr_box b = o->usable.width > 0 ? o->usable : o->box;
    // the slit's edge (unless maxOver or autoHide); the toolbar's below
    if (slit && slit->output() == o) {
        auto cut = [&](int top, int bottom, int left, int right) {
            if (int t = o->box.y + top; top > 0 && b.y < t) {
                b.height -= t - b.y;
                b.y = t;
            }
            if (int bt = o->box.y + o->box.height - bottom; bottom > 0 && b.y + b.height > bt)
                b.height = bt - b.y;
            if (int l = o->box.x + left; left > 0 && b.x < l) {
                b.width -= l - b.x;
                b.x = l;
            }
            if (int r = o->box.x + o->box.width - right; right > 0 && b.x + b.width > r)
                b.width = r - b.x;
        };
        cut(slit->strutTop(), slit->strutBottom(), slit->strutLeft(), slit->strutRight());
    }
    if (toolbar && toolbar->output() == o) {
        if (int t = toolbar->strutTop(); t > 0) {
            int top = o->box.y + t;
            if (b.y < top) {
                b.height -= top - b.y;
                b.y = top;
            }
        }
        if (int bt = toolbar->strutBottom(); bt > 0) {
            int bottom = o->box.y + o->box.height - bt;
            if (b.y + b.height > bottom)
                b.height = bottom - b.y;
        }
        if (int l = toolbar->strutLeft(); l > 0) {
            int left = o->box.x + l;
            if (b.x < left) {
                b.width -= left - b.x;
                b.x = left;
            }
        }
        if (int r = toolbar->strutRight(); r > 0) {
            int right = o->box.x + o->box.width - r;
            if (b.x + b.width > right)
                b.width = right - b.x;
        }
    }
    return b;
}

void Server::arrangeOutputs() {
    for (Output *o : outputs)
        arrangeLayers(*this, o);
    if (toolbar)
        toolbar->arrange();
    if (slit)
        slit->arrange();
    // No monitor at all (the only one unplugged, or gone while a text
    // console has it): leave the windows as they are, they get it back
    if (!haveUsableOutput())
        return;
    // keep maximized and fullscreen windows fitting their outputs
    for (Window *w : windows) {
        if (w->fullscreen) {
            if (Output *o = outputForWindow(w))
                w->moveResize(o->box.x, o->box.y, o->box.width, o->box.height);
        } else if ((w->maxH || w->maxV) && outputForWindow(w)) {
            bool h = w->maxH, v = w->maxV;
            w->maxH = w->maxV = false;
            int sx = w->savedX, sy = w->savedY, sw = w->savedW, sh = w->savedH;
            w->setMaximized(h, v);
            w->savedX = sx;
            w->savedY = sy;
            w->savedW = sw;
            w->savedH = sh;
        }
    }
}

void Server::outputLayoutChanged() {
    for (Output *o : outputs)
        o->updateBox();
    arrangeOutputs();
    if (background)
        background->render();
    if (outputMgmt)
        outputMgmt->update();
    if (!haveUsableOutput())
        return; // nothing to fit the windows to; the scale stays too
    for (Window *w : windows)
        w->ensureOnScreen();
    updateRenderScale();
}

void Server::updateRenderScale() {
    if (!haveUsableOutput())
        return; // keep it until a monitor is there again
    double s = 1.0;
    for (Output *o : outputs)
        s = std::max(s, static_cast<double>(o->wlr->scale));
    if (std::abs(s - renderScale) < 0.01)
        return;
    renderScale = s;
    xScale = s;
    for (Window *w : windows)
        for (Client *c : w->clients)
            c->scaleChanged();
    for (Unmanaged *u : unmanaged)
        xwaylandScaleChanged(u);
    if (slit) {
        for (Client *c : slit->clients())
            c->scaleChanged(); // shown at the new size
        slit->arrange();       // and told its new X11 position
    }
    loadXresources();
    if (xcursorMgr)
        wlr_xcursor_manager_load(xcursorMgr, static_cast<float>(s));
    for (Window *w : windows)
        w->redraw();
    if (toolbar)
        toolbar->update();
}

// --- menus -------------------------------------------------------------------------------

Menu *Server::openMenu() const {
    for (Menu *m : {rootMenu.get(), windowMenu.get(), workspaceMenu.get(), clientMenu.get(), customMenu.get(),
                    modeTrialMenu.get(), trayMenu.get()})
        if (m && m->visible())
            return m;
    return nullptr;
}

void Server::showMenu(Menu *m, int x, int y, bool kbd) {
    if (!m || locked)
        return;
    // the root or window menu after its file changed: read again first
    // (not while a menu is open: we may be in one of its items)
    if ((m == rootMenu.get() || m == windowMenu.get()) && !openMenu() && menuFilesChanged()) {
        bool win = m == windowMenu.get();
        Window *target = win ? m->targetWindow : nullptr;
        std::string title = win ? m->title : std::string();
        wlr_log(WLR_INFO, "menu files changed: read again");
        rebuildMenus();
        m = win ? windowMenu.get() : rootMenu.get();
        if (!m)
            return;
        if (win) {
            m->targetWindow = target;
            m->title = title;
        }
    }
    hideMenus();
    if (kbd) {
        // keyboard opened menus appear at the pointer like fluxbox
        x = static_cast<int>(cursor->x);
        y = static_cast<int>(cursor->y);
    }
    m->show(x, y);
    if (kbd)
        m->handleKey(XKB_KEY_Down);
    keyboardGrab = [this, m](uint32_t sym, unsigned, bool pressed) {
        if (!pressed)
            return true;
        if (!m->visible())
            return false;
        return m->handleKey(sym);
    };
}

void Server::hideMenus() {
    for (Menu *m : {rootMenu.get(), windowMenu.get(), workspaceMenu.get(), clientMenu.get(), customMenu.get(),
                    modeTrialMenu.get(), trayMenu.get()})
        if (m && m->visible())
            m->hide();
    if (volumeSlider)
        volumeSlider->hide();
    keyboardGrab = nullptr;
    if (m_grab.mode == Grab::Menu)
        m_grab.mode = Grab::None;
    if (m_menusStale) {
        // not now: we may be inside an item of a menu that is rebuilt
        m_menusStale = false;
        wl_event_loop_add_idle(loop, [](void *d) {
            auto *s = static_cast<Server *>(d);
            if (!s->openMenu())
                s->rebuildMenus();
            else
                s->m_menusStale = true;
        }, this);
    }
}

void Server::drawPendingUi() {
    if (toolbar)
        toolbar->drawPending();
    if (volumeSlider)
        volumeSlider->drawPending();
}

void Server::showVolumeSlider(const wlr_box &tool, int x, int y, bool beside) {
    if (locked || !volumeSlider)
        return;
    hideMenus();
    volumeSlider->show(tool, x, y, beside);
    if (!volumeSlider->visible())
        return;
    keyboardGrab = [this](uint32_t sym, unsigned, bool pressed) {
        if (!pressed)
            return true;
        if (!volumeSlider->visible())
            return false;
        return volumeSlider->handleKey(sym);
    };
}

void Server::showWindowMenu(Window *w, int x, int y, bool kbd) {
    if (!w || !windowMenu)
        return;
    windowMenu->title = w->title();
    windowMenu->targetWindow = w;
    showMenu(windowMenu.get(), x, y, kbd);
    windowMenu->targetWindow = w;
}

void Server::showClientMenu(const std::string &pattern, int x, int y, bool kbd) {
    hideMenus();
    clientMenu = buildClientMenu(*this, pattern);
    showMenu(clientMenu.get(), x, y, kbd);
}

// --- misc -----------------------------------------------------------------------------------

// Runs a short helper and waits for it (at most `timeout_ms`), in a
// session of its own (killed as a group when it takes too long).
static void runAndWait(const std::string &cmd, int timeout_ms) {
    SpawnOptions o;
    o.in = kSpawnDevNull;
    o.out = kSpawnDevNull;
    o.newSession = true;
    pid_t pid = spawnProgram({"/bin/sh", "-c", cmd}, o);
    if (pid < 0)
        return;
    for (int waited = 0; waited < timeout_ms; waited += 20) {
        if (waitpid(pid, nullptr, WNOHANG) == pid)
            return;
        usleep(20 * 1000);
    }
    kill(-pid, SIGKILL);
    waitpid(pid, nullptr, 0);
}

// D-Bus and systemd start services such as gnome-terminal-server with the
// user session's activation environment, which outlives sessions and may
// still describe a previous X11 session (DISPLAY, XDG_SESSION_TYPE=x11).
// Like other compositors, export our variables there at start and remove
// the Wayland ones at exit. Only for real sessions on a seat: a nested or
// headless compositor (tests) must not change the user's environment.
static const char *kPortalUnits = " xdg-desktop-portal.service xdg-desktop-portal-gtk.service"
                                  " xdg-desktop-portal-gnome.service xdg-desktop-portal-wlr.service";

void Server::updateActivationEnvironment(bool starting) {
    if (!session)
        return;
    static const char *vars = "WAYLAND_DISPLAY DISPLAY XDG_CURRENT_DESKTOP XDG_SESSION_TYPE "
                              "XDG_SESSION_DESKTOP FLUXBOX_SOCKET";
    std::string cmd;
    if (starting) {
        cmd = std::string("if command -v dbus-update-activation-environment >/dev/null; then "
                          "dbus-update-activation-environment --systemd ") + vars +
              "; else systemctl --user import-environment " + vars + "; fi";
        // Earlier versions exported MOZ_GTK_TITLEBAR_DECORATION=system:
        // remove it there too (other values are the user's, keep them).
        if (getenv("MOZ_GTK_TITLEBAR_DECORATION"))
            cmd += "; command -v dbus-update-activation-environment >/dev/null && "
                   "dbus-update-activation-environment --systemd MOZ_GTK_TITLEBAR_DECORATION";
        else
            cmd += "; systemctl --user unset-environment MOZ_GTK_TITLEBAR_DECORATION; "
                   "command -v dbus-update-activation-environment >/dev/null && "
                   "dbus-update-activation-environment MOZ_GTK_TITLEBAR_DECORATION=";
        // a stale XAUTHORITY of an X11 session would confuse X11 clients
        if (!getenv("XAUTHORITY"))
            cmd += "; systemctl --user unset-environment XAUTHORITY";
        if (opts.noXwayland || !xwayland)
            cmd += "; systemctl --user unset-environment DISPLAY";
        // Services of the user manager outlive sessions (it keeps running
        // while any login, e.g. ssh, exists), so a desktop portal can still
        // have the environment of an earlier (X11) session, or be a half
        // started instance that lost its display when the compositor
        // restarted: D-Bus then waits 120 s for it and every GTK app
        // (gnome-terminal, ...) hangs. Stop the portals and clear failed
        // units; D-Bus starts them again on demand, with our environment.
        cmd += std::string("; systemctl --user reset-failed") + kPortalUnits + " gnome-terminal-server.service";
        cmd += std::string("; systemctl --user --no-block stop") + kPortalUnits;
    } else {
        // the portals are clients of this compositor: end them with it
        cmd = std::string("systemctl --user unset-environment WAYLAND_DISPLAY FLUXBOX_SOCKET"
                          "; systemctl --user --no-block stop") + kPortalUnits;
    }
    runAndWait(cmd + " 2>/dev/null", 3000);
    wlr_log(WLR_INFO, "%s the D-Bus/systemd activation environment%s",
            starting ? "exported WAYLAND_DISPLAY, DISPLAY, XDG_* to" : "removed WAYLAND_DISPLAY from",
            starting ? " and stopped stale desktop portals" : " and stopped the desktop portals");
}

// A program of the user's (a key's or menu entry's command, the startup
// programs, the run dialog): with sh, in a session of its own, and not our
// child. setsid --fork starts it and ends at once (only that is reaped,
// from the event loop); the program is left to init, as a double fork did,
// so it is no zombie of a program that runs in our place after a Restart
// into it. Without fork() of the compositor (Spawn.hh).
void Server::spawn(const std::string &cmd) {
    if (trim(cmd).empty())
        return;
    pid_t pid = spawnProgram({"setsid", "--fork", "/bin/sh", "-c", cmd});
    if (pid < 0) {
        wlr_log_errno(WLR_ERROR, "could not start '%s' (setsid)", cmd.c_str());
        return;
    }
    children->reap(pid);
}

bool Server::executeCommand(const std::string &cmd, Window *target) {
    auto c = buildCommand(*this, cmd);
    if (!c)
        return false;
    CmdContext ctx;
    ctx.win = target;
    ctx.x = cursor->x;
    ctx.y = cursor->y;
    c->execute(*this, ctx);
    // keep the command object alive while delayed parts may run
    m_oneShotCommands.push_back(std::move(c));
    if (m_oneShotCommands.size() > 32)
        m_oneShotCommands.erase(m_oneShotCommands.begin());
    return true;
}

void Server::executeCommand(const std::string &cmd, CmdContext &ctx) {
    auto c = buildCommand(*this, cmd);
    if (!c)
        return;
    c->execute(*this, ctx);
    m_oneShotCommands.push_back(std::move(c));
    if (m_oneShotCommands.size() > 32)
        m_oneShotCommands.erase(m_oneShotCommands.begin());
}

uint32_t Server::nowMsec() const {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint32_t>(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

void Server::setCursorImage(const char *name) {
    if (!cursor || !xcursorMgr)
        return;
    // X11 cursor font names (as fluxbox uses them) are not in every theme;
    // fall back to the equivalent CSS/freedesktop names
    static const struct { const char *name; const char *alt[3]; } fallbacks[] = {
        {"fleur", {"move", "all-scroll", "grabbing"}},
        {"dnd-move", {"move", "fleur", "grabbing"}},
    };
    float scale = static_cast<float>(renderScale);
    if (!wlr_xcursor_manager_get_xcursor(xcursorMgr, name, scale)) {
        for (const auto &f : fallbacks) {
            if (strcmp(f.name, name) != 0)
                continue;
            for (const char *alt : f.alt)
                if (alt && wlr_xcursor_manager_get_xcursor(xcursorMgr, alt, scale)) {
                    name = alt;
                    break;
                }
        }
    }
    dropX11Cursor();
    wlr_cursor_set_xcursor(cursor, xcursorMgr, name);
    cursorShows = name;
}

void Server::hideCursor() {
    if (!cursor)
        return;
    dropX11Cursor();
    wlr_cursor_unset_image(cursor);
    cursorShows = "none";
}

void Server::showLockedCursor() {
    if (!m_lockCursorTimer)
        m_lockCursorTimer = wl_event_loop_add_timer(loop, [](void *d) -> int {
            auto *s = static_cast<Server *>(d);
            s->m_lockCursorShown = false;
            if (s->locked)
                s->hideCursor();
            return 0;
        }, this);
    if (!m_lockCursorShown || cursorShows != "default")
        setCursorImage("default");
    m_lockCursorShown = true;
    wl_event_source_timer_update(m_lockCursorTimer, kLockCursorMs);
}

void Server::endLockedCursor() {
    m_lockCursorShown = false;
    if (m_lockCursorTimer)
        wl_event_source_timer_update(m_lockCursorTimer, 0);
}

// X11 applications give cursors in X11 pixels (a game's cursor image, or
// Xcursor.size = 24 x scale): show them at 1/xScale like their windows.
// A cursor surface would be shown at its buffer size, i.e. scaled up.
void Server::setX11Cursor(wlr_surface *s, int hx, int hy) {
    dropX11Cursor();
    if (!s) {
        wlr_cursor_set_surface(cursor, nullptr, 0, 0);
        cursorShows = "none";
        return;
    }
    cursorShows = "client";
    m_xCursorSurface = s;
    m_xCursorHotX = hx;
    m_xCursorHotY = hy;
    m_xCursorCommit.connect(&s->events.commit, [this](void *) { showX11Cursor(); });
    m_xCursorDestroy.connect(&s->events.destroy, [this](void *) {
        dropX11Cursor();
        wlr_cursor_set_buffer(cursor, nullptr, 0, 0, 1.0f);
        cursorShows = "none";
    });
    showX11Cursor();
}

void Server::showX11Cursor() {
    if (!m_xCursorSurface)
        return;
    wlr_buffer *b = m_xCursorSurface->buffer ? &m_xCursorSurface->buffer->base : nullptr;
    float sc = static_cast<float>(xScale);
    wlr_cursor_set_buffer(cursor, b, static_cast<int32_t>(std::lround(m_xCursorHotX / sc)),
                          static_cast<int32_t>(std::lround(m_xCursorHotY / sc)), sc);
}

std::string Server::describeSurface(wlr_surface *surf) const {
    std::string role = surf->role && surf->role->name ? surf->role->name : "no role";
    wlr_surface *root = wlr_surface_get_root_surface(surf);
    std::string who = "?";
    for (Window *w : windows)
        for (Client *c : w->clients)
            if (c->surface() == root) {
                who = "'" + c->displayTitle() + "' (" + (w->active() == c ? "the shown tab" : "a hidden tab") +
                      (w->isVisible() ? "" : ", its window hidden") + ")";
            }
    pid_t pid = 0;
    wl_client_get_credentials(wl_resource_get_client(surf->resource), &pid, nullptr, nullptr);
    return "surface " + role + (root != surf ? " (a subsurface)" : "") + " of " + who + " pid " + std::to_string(pid);
}

void Server::hiddenSurfacesFrameDone(const wlr_box *area, const timespec *now) {
    // wlroots only calls back surfaces it shows on an output. A window can
    // have surfaces that are not shown: Firefox keeps one at -200,-200
    // outside its window (cut off by our frame, or off screen when the
    // window is at the screen's top left) and its GPU drawing waits for
    // that surface's frame callback: Firefox froze on NVIDIA.
    for (Window *w : windows) {
        if (!w->isVisible() || !w->contentTree)
            continue;
        wlr_box fb = w->frameBox(), inter;
        if (area && !wlr_box_intersection(&inter, &fb, area))
            continue;
        hiddenBuffersFrameDone(&w->contentTree->node, now);
        // its tabs not shown: called back while they have a size or state
        // they were sent and have not drawn, so that they follow the
        // window as the shown one does (a maximize ended, a resize). Else
        // a program lays itself out only when it is shown again, with what
        // it had: gnome-terminal then asked for its rows and columns of
        // the maximized window, and the window jumped back to that size.
        for (Client *c : w->clients)
            if (c != w->active() && c->surface() && c->configureNotDrawn())
                wlr_surface_for_each_surface(
                    c->surface(),
                    [](wlr_surface *s, int, int, void *d) {
                        wlr_surface_send_frame_done(s, static_cast<const timespec *>(d));
                    },
                    const_cast<timespec *>(now));
    }
    // surfaces not in the scene (no role yet, a drag icon after the drag)
    if (!area)
        for (wlr_surface *surf : m_outsideSurfaces)
            wlr_surface_send_frame_done(surf, now);
}

// Like wlr_scene_node_for_each_buffer, but a surface cut off completely by
// a clip has its buffer node disabled by wlroots: include those (trees
// are disabled for unmapped surfaces: skip them).
void Server::hiddenBuffersFrameDone(wlr_scene_node *node, const timespec *now) {
    if (node->type == WLR_SCENE_NODE_TREE) {
        if (!node->enabled)
            return;
        wlr_scene_node *child;
        wl_list_for_each(child, &wlr_scene_tree_from_node(node)->children, link)
            hiddenBuffersFrameDone(child, now);
        return;
    }
    if (node->type != WLR_SCENE_NODE_BUFFER)
        return;
    wlr_scene_buffer *b = wlr_scene_buffer_from_node(node);
    if (b->primary_output && node->enabled)
        return; // wlroots does it
    if (wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(b))
        wlr_surface_send_frame_done(ss->surface, now);
}

void Server::cursorFrameDone(const timespec *now) {
    // XWayland waits for it before it sends the next cursor image
    if (m_xCursorSurface)
        wlr_surface_send_frame_done(m_xCursorSurface, now);
}

void Server::dropX11Cursor() {
    m_xCursorCommit.disconnect();
    m_xCursorDestroy.disconnect();
    m_xCursorSurface = nullptr;
}

void Server::warpCursor(double lx, double ly) {
    wlr_cursor_warp(cursor, nullptr, lx, ly);
    processCursorMotion(nowMsec(), false);
}

void Server::notifyWindowChanged(Window *w) {
    if (toolbar)
        toolbar->update();
    if (foreignToplevels && w)
        foreignToplevels->update(w);
}

void Server::notifyFocusChanged() {
    if (toolbar)
        toolbar->update();
}

} // namespace fbwl
