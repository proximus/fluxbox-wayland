// Server.hh - the compositor: owns wlroots objects, windows, workspaces.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "AdaptiveSync.hh"
#include "Config.hh"
#include "KeysParser.hh"
#include "Listener.hh"
#include "OutputModes.hh"
#include "Theme.hh"
#include "wlr.hh"

#include <functional>
#include <list>
#include <map>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

struct xkb_compose_table;

namespace fbwl {

class Background;
class Client;
class Command;
class ForeignToplevelManager;
class Ipc;
class Keys;
class LayerSurface;
class Menu;
class VolumeSlider;
class Output;
class SyncBuffers;
class ProcessRunner;
class ChildReaper;
class Audio;
class Mpris;
class Brightness;
class LevelOsd;
class OutputManagement;
class Remember;
class Logind;
class Slit;
class TextDialog;
class Toolbar;
class Unmanaged;
class ScreenIdle;
class Clipboard;
class Tooltip;
class SceneImage;
class Tray;
class Window;
struct CmdContext;

// fluxbox layers, top to bottom
enum class Layer : int { AboveDock = 0, Dock, Top, Normal, Bottom, Desktop, Count };
Layer layerFromFluxboxNumber(int n);   // 2, 4, 6, 8, 10, 12
int layerToFluxboxNumber(Layer l);
bool parseLayer(const std::string &s, Layer &out);
const char *layerName(Layer l);

enum class FocusModel { Click, Mouse, StrictMouse };

// Attached to scene nodes (node->data) so hit testing finds the owner.
struct NodeTag {
    enum Kind { None, Window, LayerSurface, Menu, Toolbar, Unmanaged, Background, Osd, Slit } kind = None;
    void *ptr = nullptr;
};

struct Options {
    std::string configDir;     // default ~/.fluxbox
    std::string rcFile;        // -rc
    std::string startupCmd;    // -s
    bool noXwayland = false;
    bool noSlit = false;       // -no-slit
    bool debug = false;
    std::vector<std::string> argv; // for restart
};

class Server {
public:
    Server();
    ~Server();

    bool init(const Options &opts);
    int run();
    void quit(int code = 0);
    // Restart without a program (also "startfluxbox"/"fluxbox" from X11
    // menus, and SIGHUP): everything is read again in the running
    // compositor, the applications keep running (softRestart). With another
    // program: exec it (ends the session, Wayland clients lose their
    // connection), e.g. "Restart fluxbox-wayland" for a new version.
    void restart(const std::string &cmd = {});
    void softRestart();
    void reconfigure();
    void reloadStyle();
    void setStyle(const std::string &path);

    // --- core wlroots objects -------------------------------------------------
    wl_display *display = nullptr;
    wl_event_loop *loop = nullptr;
    wlr_backend *backend = nullptr;
    wlr_session *session = nullptr;
    wlr_renderer *renderer = nullptr;
    // whether a program's window can have round corners (the bundled
    // wlroots' rounded clip and a renderer that draws it); without, a round
    // corner stays in the decorations (as round as they are high)
    bool roundsContent() const;
    wlr_allocator *allocator = nullptr;
    wlr_compositor *compositor = nullptr;
    wlr_scene *scene = nullptr;
    wlr_scene_output_layout *sceneLayout = nullptr;
    wlr_output_layout *outputLayout = nullptr;
    wlr_xdg_shell *xdgShell = nullptr;
    wlr_layer_shell_v1 *layerShell = nullptr;
    wlr_xwayland *xwayland = nullptr;
    wlr_seat *seat = nullptr;
    wlr_cursor *cursor = nullptr;
    wlr_xcursor_manager *xcursorMgr = nullptr;
    wlr_xdg_decoration_manager_v1 *xdgDecoMgr = nullptr;
    wlr_server_decoration_manager *kdeDecoMgr = nullptr;
    wlr_xdg_activation_v1 *xdgActivation = nullptr;
    wlr_xdg_system_bell_v1 *systemBell = nullptr;
    wlr_pointer_constraints_v1 *pointerConstraints = nullptr;
    wlr_relative_pointer_manager_v1 *relativePointer = nullptr;
    wlr_idle_notifier_v1 *idleNotifier = nullptr;
    wlr_idle_inhibit_manager_v1 *idleInhibit = nullptr;
    wlr_cursor_shape_manager_v1 *cursorShape = nullptr;
    wlr_session_lock_manager_v1 *lockManager = nullptr;
    wlr_virtual_keyboard_manager_v1 *virtualKeyboard = nullptr;
    wlr_virtual_pointer_manager_v1 *virtualPointer = nullptr;
    wlr_keyboard_shortcuts_inhibit_manager_v1 *shortcutsInhibit = nullptr;
    wlr_output_power_manager_v1 *outputPower = nullptr;
    wlr_pointer_gestures_v1 *pointerGestures = nullptr;

    // --- scene layers (bottom to top) ------------------------------------------
    wlr_scene_tree *bgTree = nullptr;
    wlr_scene_tree *layerTree[4] = {}; // background, bottom, top, overlay layer shell
    wlr_scene_tree *winTree[static_cast<int>(Layer::Count)] = {};
    wlr_scene_tree *toolbarTree = nullptr;
    wlr_scene_tree *unmanagedTree = nullptr;
    wlr_scene_tree *menuTree = nullptr;
    wlr_scene_tree *osdTree = nullptr;
    wlr_scene_tree *dragTree = nullptr;
    wlr_scene_tree *lockTree = nullptr;
    wlr_scene_tree *stagingTree = nullptr; // disabled; holds client trees not in a window
    wlr_scene_tree *treeFor(Layer l) { return winTree[static_cast<int>(l)]; }

    // --- state -----------------------------------------------------------------
    Options opts;
    Config config;
    Theme theme;
    std::unique_ptr<Keys> keys;
    std::unique_ptr<Menu> rootMenu, windowMenu, workspaceMenu, clientMenu, customMenu;
    std::unique_ptr<Toolbar> toolbar;
    std::unique_ptr<Slit> slit; // X11 dock apps (nullptr with -no-slit)
    std::unique_ptr<TextDialog> dialog; // the open text dialog (run, CommandDialog, ...)
    // the compose table of the locale (dead keys, Compose sequences,
    // ~/.XCompose) for what is typed into text dialogs; null without one
    xkb_compose_table *composeTable();
    void closeDialog(); // hides it now, deletes it a moment later (it may be the caller)
    std::unique_ptr<Remember> remember;
    std::unique_ptr<Background> background;
    std::unique_ptr<Ipc> ipc;
    std::unique_ptr<OutputManagement> outputMgmt;
    std::unique_ptr<ForeignToplevelManager> foreignToplevels;
    std::unique_ptr<ScreenIdle> screenIdle; // switches the monitors off when idle
    std::unique_ptr<Logind> logind;         // locks before the system sleeps
    std::unique_ptr<Clipboard> clipboard;   // what was copied outlives its program
    std::unique_ptr<Tooltip> tooltip;       // the whole title of a cut off button or tab
    std::unique_ptr<ProcessRunner> processes; // programs whose answer is read (ddcutil)
    std::unique_ptr<ChildReaper> children;    // the setsid of a program started (spawn)
    std::unique_ptr<Audio> audio;            // SetVolume, ToggleMute, ToggleMicMute, the volume tool (libpulse)
    std::unique_ptr<Mpris> mpris;            // MediaPlayPause, MediaNext, ... (MPRIS)
    std::unique_ptr<Brightness> brightness;  // SetBrightness (DDC/CI)
    std::unique_ptr<LevelOsd> levelOsd;      // the volume and brightness level on screen
    std::unique_ptr<VolumeSlider> volumeSlider; // a left click on the volume tool
    // the slider at the volume tool `tool` (its box), centred on x; closed
    // with the menus (hideMenus)
    // the volume slider at the toolbar's volume tool (layout box), at the
    // pointer's x (or y beside a vertical toolbar)
    void showVolumeSlider(const wlr_box &tool, int x, int y, bool beside);
    // before an output's frame: the toolbar and the slider drawn if asked
    // for (at most once a frame however often they changed)
    void drawPendingUi();
    void refreshTooltipSoon();              // a title changed, buttons came or went: look again
    // the topmost node at a point that takes input: not the drag icons (a
    // program's drag icon is under the pointer; counted, the drag and its
    // drop went to it instead of the window below: Firefox' tabs popped out
    // as windows and Firefox waited for the drop forever)
    wlr_scene_node *inputNodeAt(double lx, double ly, double *nx, double *ny) const;

    // --- the lock screen (ext-session-lock: swaylock and the like) ---------------
    // Starts session.lockCommand unless a lock screen already has the
    // session (also when locked without one: it crashed). At most one start
    // every few seconds.
    void lockScreen(const std::string &why);
    std::string lockCommand() const;      // session.lockCommand, default "swaylock -f"
    bool lockerRunning() const { return m_lock != nullptr; }
    bool lockShownOnAllOutputs() const;   // every monitor shows the lock screen
    int lockStarts = 0;                   // how often the lock command was started
    std::unique_ptr<Tray> tray;             // the system tray (toolbar systemtray tool)
    // fluxbox-wayland-xembed: X11 programs' tray icons (XEmbed) into the tray
    pid_t m_xembedPid = 0;
    wl_event_source *m_xembedTimer = nullptr;
    void startXembed();
    void reapXembed(bool wait);
    std::unique_ptr<Menu> trayMenu;         // the open menu of a tray item
    void showTrayMenu(std::unique_ptr<Menu> m, int x, int y);

    std::list<Output *> outputs;
    std::vector<Window *> windows;   // creation order
    std::list<Window *> focusOrder;  // most recently focused first
    // fluxbox-remote-wayland result: what the last command that has one
    // found (ClientPatternTest)
    std::string commandResult;
    std::list<Unmanaged *> unmanaged;
    std::list<LayerSurface *> layerSurfaces;
    Window *focused = nullptr;
    LayerSurface *focusedLayer = nullptr;
    int currentWorkspace = 0;
    int workspaceCount = 4;
    std::vector<std::string> workspaceNames;
    FocusModel focusModel = FocusModel::Click;
    bool mouseTabFocus = false; // tabFocusModel SloppyTabFocus: a tab under the pointer becomes the active one
    bool showingDesktop = false;
    bool locked = false;
    double renderScale = 1.0; // max output scale, used for internal buffers
    // X11 pixels per layout pixel. Like KDE and Hyprland, X11 applications
    // are not scaled up: XWayland sees the real resolution, they draw at it
    // (sharp, games keep their full resolution) and get the DPI (Xft.dpi)
    // to draw text at the right size. We convert their coordinates.
    double xScale = 1.0;
    std::string socketName;
    std::string xDisplayName;

    // --- window icons (WindowIcon.cc) ---------------------------------------------
    // the icon theme: session.iconTheme, else GNOME's / GTK's setting, else hicolor
    const std::string &iconTheme();
    uint64_t iconGeneration = 0;               // bumped on reconfigure: icons are looked up again
    std::map<uint32_t, Client *> x11Clients;   // managed X11 windows by id
    void fetchX11Icon(uint32_t window);        // reads _NET_WM_ICON; only from wlroots' X11 event handling
    uint32_t x11IconAtom();                    // the _NET_WM_ICON atom (its reply read on first use)
    uint32_t netWmIconAtom = 0;

    // --- windows / focus ---------------------------------------------------------
    void addWindow(Window *w);
    void removeWindow(Window *w);
    void focusWindow(Window *w, bool raise = false);
    // whether w may take the focus from the focused window (a new window, or
    // its own request): not with focus protection Deny on it or Lock on the
    // focused one, nor while typing (noFocusWhileTypingDelay); its own
    // dialogs and their parent always
    bool focusRequestAllowed(Window *w) const;
    // a request by w for the focus (activation): the focus, or urgent if not allowed
    void requestFocus(Window *w, Client *c = nullptr);
    void focusLayer(LayerSurface *l);
    void unfocus();
    void revertFocus(); // focus the next best window after the focused one went away
    void setKeyboardFocus(wlr_surface *surface);
    void raiseWindow(Window *w);
    void lowerWindow(Window *w);
    void restack(); // reapply stacking for transients
    Window *windowAt(double lx, double ly, wlr_surface **surface = nullptr, double *sx = nullptr,
                     double *sy = nullptr);
    std::vector<Window *> windowsOnWorkspace(int ws, bool include_minimized = true) const;
    std::vector<Window *> stackingOrder(); // top first, visible windows
    void cycleWindows(int dir, const std::string &options, const std::string &pattern);
    void focusDirection(int dx, int dy);

    // --- workspaces --------------------------------------------------------------
    void setWorkspace(int n);
    void nextWorkspace(int delta, bool wrap = true);
    void addWorkspace();
    void removeLastWorkspace();
    void setWorkspaceName(int n, const std::string &name);
    std::string workspaceName(int n) const;
    void sendToWorkspace(Window *w, int n, bool follow);
    void showDesktop();
    void workspacesChanged();

    // --- outputs -----------------------------------------------------------------
    Output *outputAt(double lx, double ly) const;
    Output *outputForWindow(const Window *w) const;
    Output *primaryOutput() const;
    Output *outputByIndex(int idx) const; // 0 based, in layout order
    int outputIndex(const Output *o) const;
    Output *cursorOutput() const;
    bool haveUsableOutput() const; // an output with a size (not one being set up)
    wlr_box usableArea(const Output *o) const;
    wlr_box fullArea(const Output *o) const;
    void arrangeOutputs(); // layer shell, toolbar, struts
    void outputLayoutChanged();
    void updateRenderScale();
    // FBWL_SCALE or session.screen0.scale; false when there is none (or
    // "auto"): each monitor then gets its own from its size (autoScale)
    bool scaleSetting(double &s) const;
    double scaleFor(const wlr_output *o, int widthPx, int heightPx) const; // the setting, else autoScale
    std::string scaleSettingText() const; // "auto" or the number: what was applied (m_appliedScale)
    std::string m_appliedScale;           // the scale setting the outputs have; Reconfigure only acts on a change
    std::string rendererName;       // the running renderer: gles2, vulkan or pixman
    std::string configuredRendererSetting() const; // session.renderer: auto, gles2, vulkan, pixman
    std::string rcPath() const;     // the init file in use
    void setScale(double s);        // all outputs, applied right away
    void applyScales();             // each output its scaleFor (the setting or its automatic one)
    // session.screen0.output.<name>.<key> (init-wayland): mode, scale,
    // position, transform, adaptiveSync
    std::string outputSetting(const std::string &name, const std::string &key) const;
    // A monitor's own name: its model and serial number as it tells them,
    // spaces as _ ("AORUS_FO32U2P_23123B004321"), "" when it tells none.
    // Settings are looked for under the monitor on this port
    // (AORUS_..._23123B004321@DP-1: HDMI may need others), the monitor (it
    // follows the monitor to another port), then the port (DP-1).
    static std::string outputId(const wlr_output *o);
    std::map<std::string, std::string> m_outputIds; // port name: its monitor's name
    std::vector<std::string> outputNames(const std::string &port) const; // in that order
    // where an output's settings are written: its monitor's name when that
    // has settings already, else the port's
    std::string outputKeyName(const std::string &port) const;
    // mode, position, transform and adaptive sync from the settings; with
    // `changedOnly` only when they changed since they were applied (what
    // wlr-randr or kanshi set stays otherwise)
    void applyOutputSettings(Output *o, bool changedOnly);
    std::string outputSettingsText(const std::string &name) const;
    std::map<std::string, std::string> m_appliedOutput; // name: outputSettingsText applied
    // an output's state as wlr-output-management (wlr-randr) set it, saved
    // in init-wayland
    void saveOutputState(Output *o);
    // the Scale menu: `value` (a number or auto) into the monitor's own
    // scale setting when it has one, else session.screen0.scale; applied
    void setOutputScaleSetting(const std::string &port, const std::string &value);
    // adaptive sync (VRR): a monitor's setting (AdaptiveSync.hh; unknown
    // values count as the default), whether a visible fullscreen window is
    // on it, and so what it should do now
    AdaptiveSyncMode adaptiveSyncMode(const std::string &port) const;
    // HDR (Hdr.hh): its setting (session.screen0.output.<name>.hdr), and
    // the menu's: written to init-wayland, applied at once
    bool hdrWanted(const std::string &port) const;
    void setHdrSetting(const std::string &port, bool on);
    // a fullscreen window shown on o (gameOnly: only one that shows a game)
    bool fullscreenShownOn(const Output *o, bool gameOnly = false) const;
    AdaptiveSyncPlan adaptiveSyncPlan(const Output *o) const;
    // Tearing (tearing-control-v1): a game asks for its frames to be shown
    // at once, not at the next refresh (vsync off: the lowest latency, it
    // may tear). Allowed with session.screen0.allowTearing (init-wayland).
    wlr_tearing_control_manager_v1 *tearingControl = nullptr;
    wlr_content_type_manager_v1 *contentTypes = nullptr; // what a window shows (content-type-v1)
    wlr_color_manager_v1 *colorManager = nullptr;        // how programs encode their pictures (color-management-v1)
    bool allowTearing = false;
    // the client whose frames may tear on a monitor now: the focused window
    // shown fullscreen on it, its surface asking for async presentation;
    // nullptr when none (or tearing is not allowed)
    Client *tearingClient(const Output *o) const;
    std::string tearingHint(const Client *c) const; // "async" or "vsync" (_windows)
    // what the client shows: "none", "photo", "video" or "game", as the apps
    // file's [ContentType] for its window says, else as it says itself
    // (_windows, (contenttype=...) in patterns, adaptiveSync auto)
    const char *contentType(const Client *c) const;
    // color-management-v1 (#5), with a renderer that converts (Vulkan)
    void createColorManager();
    // FBWL_TEST_OUTPUT_VRR=1: outputs count as having adaptive sync on for
    // holding them steady (the tests' headless ones cannot have it)
    bool testOutputVrr = false;
    // the Adaptive sync menu: into the monitor's own setting
    void setAdaptiveSyncSetting(const std::string &port, AdaptiveSyncMode m);
    void loadXresources();          // ~/.Xresources and Xft.dpi into XWayland
    // Try a display mode: applied at once, kept when the user says so in
    // the menu that comes up, else the previous mode is back after 15 s
    // (a mode the monitor cannot show must not leave a black screen).
    // Kept modes are saved as session.screen0.output.<name>.mode.
    bool tryOutputMode(Output *o, const ModeInfo &m);
    void endModeTrial(bool keep);
    void outputGone(Output *o);
    Output *outputByName(const std::string &name) const;
    std::unique_ptr<Menu> modeTrialMenu;

    // --- menus -------------------------------------------------------------------
    void showMenu(Menu *m, int x, int y, bool from_keyboard = false);
    void hideMenus();
    Menu *openMenu() const;
    void rebuildMenus();
    // like fluxbox: the root and window menu are read again when they open
    // after one of their files changed (no Reconfigure needed)
    std::vector<std::pair<std::string, std::string>> m_menuStamps; // file, its time and size
    bool menuFilesChanged() const;
    void showWindowMenu(Window *w, int x, int y, bool kbd);
    void showClientMenu(const std::string &pattern, int x, int y, bool kbd);

    // --- misc --------------------------------------------------------------------
    void spawn(const std::string &cmd);
    bool executeCommand(const std::string &cmd, Window *target = nullptr); // for IPC/menus
    // Reconfigure, Restart and a style read again (SetStyle) done (all are
    // done after the command that asked for them, in an idle callback):
    // _reloads, for the tests to wait for
    uint64_t reloads = 0;
    void executeCommand(const std::string &cmd, CmdContext &ctx);
    void scheduleRedraw();      // decorations, toolbar after theme change
    void saveRC();
    uint32_t nowMsec() const;
    // "surface xdg_toplevel of 'Title' (the shown tab) pid 123", for logs
    std::string describeSurface(wlr_surface *surf) const;
    void setCursorImage(const char *name);
    void hideCursor(); // no cursor image: over the black of a locked screen
    // locked: the cursor is ours, shown while the mouse moves (the screen
    // is alive) and gone kLockCursorMs after it stopped (an OLED)
    static constexpr int kLockCursorMs = 3000;
    void showLockedCursor();
    void endLockedCursor();
    // what the cursor shows: an xcursor name, "client" (a program's image)
    // or "none" (_cursor)
    std::string cursorShows = "default";
    void warpCursor(double lx, double ly);
    void notifyWindowChanged(Window *w); // title, state: toolbar, foreign toplevel
    void notifyFocusChanged();
    std::string fluxboxDir() const;

    // --- input (Input.cc) ----------------------------------------------------------
    struct Keyboard {
        Server &s;
        wlr_keyboard *kb;
        Listener modifiers, key, destroy;
        bool isVirtual = false;  // from a program (virtual-keyboard): its own keymap
        std::string layout;      // what it got, for the _input query
        Keyboard(Server &srv, wlr_keyboard *k) : s(srv), kb(k) {}
    };
    std::list<std::unique_ptr<Keyboard>> keyboards;
    struct Pointer {
        wlr_input_device *dev;
        Listener destroy;
        std::string applied; // what it got, for the _input query
    };
    std::list<std::unique_ptr<Pointer>> pointers;
    // session.keyboard.* / session.pointer.* / session.touchpad.* (InputConfig)
    void applyKeyboardSettings(Keyboard *k, bool keymap);
    // a held key whose command repeats (SetVolume): run again at the
    // keyboard's repeat rate until it is released
    void startBindingRepeat(Keyboard *k, uint32_t keycode, Command *cmd);
    void stopBindingRepeat();
    // The keyboard layout (XKB group) of session.keyboard.layout se,us: the
    // same on every keyboard of the seat (one plugged in gets it), not on
    // virtual keyboards (their own keymap and group). An XKB option that
    // switches it (grp:alt_shift_toggle) on one keyboard switches it on all.
    // layoutPerWindow: each window its own, set again when it is focused.
    uint32_t keyboardLayout = 0;
    uint32_t keyboardLayoutCount() const;
    std::string keyboardLayoutName(uint32_t index) const; // se, us
    std::string keyboardLayoutLongName(uint32_t index) const; // Swedish, English (US): the keymap's
    void setKeyboardLayout(uint32_t index);
    // session.keyboard.layout (and variant) in init-wayland with a layout
    // added at the end / removed; the active one stays active (when it is
    // the one removed: the first), the windows' own ones too
    void addKeyboardLayout(const std::string &code, const std::string &variant);
    void removeKeyboardLayout(uint32_t index);
    void keyboardLayoutFocused(Window *w); // layoutPerWindow: its layout again
    bool m_keymapChanging = false;         // a keymap is set: its group 0 is no switch
    // FBWL_TEST_KEYBOARD=1: a keyboard that is no program's (tests: headless
    // has none), keys sent with the _testkey query
    wlr_keyboard *m_testKeyboard = nullptr;
    void applyPointerSettings(Pointer *p);
    void applyInputSettings();   // all devices (Reconfigure)
    std::string describeInput() const; // for the _input query
    unsigned currentModifiers() const;
    void beginMove(Window *w);
    void beginResize(Window *w, uint32_t edges);
    void beginTabbing(Window *w, Client *c);
    std::string describeTabDrag() const; // _tabdrag: where the dragged tab would go now
    void endGrab(bool cancel = false);
    void applyPendingResize(); // called before outputs render a frame
    void showResizeOutline(const wlr_box *frame); // nullptr hides it
    // where a tab dragged with StartTabbing goes when let go at cx,cy: into
    // another window, a window of its own at the pointer, the whole window
    // moved there (its only tab), or nowhere (over its own window)
    struct TabDrop {
        enum Kind { None, Attach, Detach, Move, Reorder } kind = None;
        Window *target = nullptr;
        wlr_box box{}; // the outline: the target window, or where the window will be
        int pos = -1;  // Attach/Reorder over a titlebar: before that tab (-1: last)
        wlr_box marker{}; // the spot between the tabs, when pos >= 0
    };
    TabDrop tabDropAt(double cx, double cy);
    void showTabDrag(double cx, double cy); // the tab under the pointer and the outline of where it goes
    void hideTabDrag();
    void cursorFrameDone(const timespec *now); // an X11 cursor surface we show as a buffer
    // frame callbacks for surfaces of visible windows that are not shown
    // (outside the window or the screen), and for their tabs not shown
    // while those have a size or state they have not drawn; area: only
    // windows on it, or all
    void hiddenSurfacesFrameDone(const wlr_box *area, const timespec *now);
    void hiddenBuffersFrameDone(wlr_scene_node *node, const timespec *now);
    bool grabActive() const { return m_grab.mode != Grab::None; }
    // true while the user moves or resizes `w` interactively
    bool isMovingOrResizing(const Window *w) const {
        return w && m_grab.win == w && (m_grab.mode == Grab::Move || m_grab.mode == Grab::Resize);
    }
    void clientGone(Client *c);
    void processCursorMotion(uint32_t time, bool from_device = true);
    void cancelKeyChain();
    void setKeyMode(const std::string &mode);
    void pointerFocusUpdate(); // re-evaluate pointer focus after stacking changes

    // Grabs the keyboard for a menu or other internal UI.
    std::function<bool(uint32_t keysym, unsigned mods, bool pressed)> keyboardGrab;

private:
    friend class Output;
    // init helpers
    bool initBackend();
    bool createRenderer();
    bool tryRenderer(const char *name); // nullptr: wlroots' automatic choice
    void updateActivationEnvironment(bool starting);
    void initProtocols();
    void initXwayland();
    void initInput();
    void loadConfig();
    void runStartup();
    void runRootCommand();   // session.screen0.rootCommand (the wallpaper)
    void reloadEverything(bool restart); // Reconfigure, and Restart with rootCommand

    // handlers (Input.cc)
    void onNewInput(wlr_input_device *dev);
    void onCursorMotion(wlr_pointer_motion_event *ev);
    void onCursorMotionAbsolute(wlr_pointer_motion_absolute_event *ev);
    void onCursorButton(wlr_pointer_button_event *ev);
    void onCursorAxis(wlr_pointer_axis_event *ev);
    void onCursorFrame();
    bool onKey(Keyboard *kb, wlr_keyboard_key_event *ev);
    void updateCapabilities();
    bool handleMouseBinding(KeyStep::Type type, int button, unsigned ctx, Window *win, bool &consumed);

    struct Grab {
        enum Mode { None, Move, Resize, Tabbing, Pending, FrameButton, Menu } mode = None;
        Window *win = nullptr;
        Client *client = nullptr;
        double startX = 0, startY = 0; // cursor at grab start
        int winX = 0, winY = 0, winW = 0, winH = 0;
        uint32_t edges = 0;
        int button = 0;
        unsigned context = 0;
        unsigned mods = 0;
        int frameButton = -1;   // index of pressed titlebar button
        bool moved = false;
        bool passToClient = false;
        // resize geometry waiting for the next output frame
        bool resizePending = false;
        int pendX = 0, pendY = 0, pendW = 0, pendH = 0;
        bool outline = false; // fluxbox' outline resize: applied on release
        std::vector<int> pressedButtons;
    } m_grab;

    struct ClickState {
        uint32_t time = 0;
        int button = 0;
        unsigned context = 0;
        Window *win = nullptr;
    } m_lastClick;

    std::vector<uint32_t> m_consumedKeys; // keycodes swallowed by bindings
    struct BindingRepeat {
        uint32_t keycode = 0;
        Command *cmd = nullptr;
        int rate = 25, delay = 600;
        wl_event_source *timer = nullptr;
    } m_bindingRepeat;
    uint32_t m_keyInBinding = 0;           // the key press being handled by a binding now
    uint32_t m_lastKeyPressMs = 0;         // for noFocusWhileTypingDelay
    uint32_t m_lastBellMs = 0;             // session.bellCommand, not more often than every 200 ms
    std::unordered_set<wlr_surface *> m_dragIconSurfaces; // icons of drags going on (in the scene)
    std::unordered_set<wlr_surface *> m_outsideSurfaces;  // committed surfaces not in the scene
    // Diagnostic (explicit sync, Firefox on NVIDIA): a buffer an explicit
    // sync client committed is watched until it is released; one that is
    // neither the surface's current buffer nor released after 3 s is
    // logged (a program waiting for its release point waits forever), and
    // again when it is released.
    std::unique_ptr<SyncBuffers> m_sync; // explicit sync programs' buffers: held long, traced
    bool m_bellRung = false;
    bool m_typed = false;                  // a key was pressed at all
    Client *m_activatedClient = nullptr;   // last client told it is activated
    bool m_cycling = false;                // MRU focus cycling in progress
    xkb_compose_table *m_composeTable = nullptr;
    bool m_composeLoaded = false;
    bool m_menusStale = false;             // config reloaded while a menu was open
    wl_event_source *m_hiddenFrameTimer = nullptr;
    struct ModeTrial {
        Output *output = nullptr;
        ModeInfo previous, mode;
        int secondsLeft = 0;
        wl_event_source *timer = nullptr;
    } m_trial;
    void updateModeTrialMenu();
    wlr_scene_tree *m_outline = nullptr;
    wlr_scene_rect *m_outlineRects[4] = {};
    std::unique_ptr<SceneImage> m_tabGhost; // the dragged tab, under the pointer (in dragTree)
    wlr_scene_rect *m_tabMarker = nullptr;  // where between the tabs it goes
    TabDrop m_tabDrop;                      // what showTabDrag showed
    bool m_hiddenFramePending = false;
    std::vector<Window *> m_cycleList;
    std::vector<Window *> m_desktopShown;  // windows iconified by ShowDesktop
    std::vector<std::unique_ptr<Command>> m_oneShotCommands;
    void endCycling();
    wlr_surface *m_pointerFocusSurface = nullptr;
    // the scene buffer of the client surface a button press went to (an
    // implicit grab): motion goes to it until the release, at where it is
    // then; nullptr once it is destroyed
    wlr_scene_buffer *m_grabBuffer = nullptr;
    Listener m_grabBufferDestroy;
    void setGrabBuffer(wlr_scene_buffer *b);
    wl_event_source *m_autoRaiseTimer = nullptr;
    wl_event_source *m_lockCursorTimer = nullptr; // hides the cursor while locked
    bool m_lockCursorShown = false;
    Window *m_autoRaiseTarget = nullptr;
    int m_exitCode = 0;
    bool m_restart = false;
    std::string m_restartCmd;

    // listeners
    Listener m_newOutput, m_layoutChange, m_newInput, m_newXdgToplevel, m_newXdgPopup,
        m_newLayerSurface, m_newXdgDecoration, m_newKdeDecoration, m_xwlReady, m_xwlNewSurface,
        m_cursorMotion, m_cursorMotionAbs, m_cursorButton, m_cursorAxis, m_cursorFrame,
        m_requestCursor, m_requestSetSelection, m_requestSetPrimary, m_requestStartDrag,
        m_startDrag, m_activationRequest, m_systemBell, m_newConstraint, m_inhibitCreate, m_newLock,
        m_newVirtualKeyboard, m_newVirtualPointer, m_cursorShapeRequest, m_outputPowerSetMode,
        m_backendDestroy, m_xCursorCommit, m_xCursorDestroy, m_newSurface;
    // an X11 cursor image (X11 pixels), shown at 1/xScale like X11 windows
    wlr_surface *m_xCursorSurface = nullptr;
    int m_xCursorHotX = 0, m_xCursorHotY = 0;
    void setX11Cursor(wlr_surface *s, int hx, int hy);
    void showX11Cursor();
    void dropX11Cursor();

    void onNewOutput(wlr_output *o);
    void onNewXdgToplevel(wlr_xdg_toplevel *t);
    void onNewXdgPopup(wlr_xdg_popup *p);
    void onNewXwaylandSurface(wlr_xwayland_surface *xs);
    void onNewLayerSurface(wlr_layer_surface_v1 *ls);
    void onNewSessionLock(wlr_session_lock_v1 *lock);
    void initWindowIcons();        // xdg-toplevel-icon
    void initX11Icons();           // _NET_WM_ICON, when XWayland is ready
    void windowIconsReconfigured();
    wlr_xdg_toplevel_icon_manager_v1 *m_toplevelIconMgr = nullptr;
    Listener m_setToplevelIcon;
    std::string m_iconTheme;
    bool m_iconThemeRead = false;

    struct SessionLock;
    std::unique_ptr<SessionLock> m_lock;
    uint32_t m_lockStartMs = 0;
    xcb_intern_atom_cookie_t m_netWmIconCookie{};
    bool m_netWmIconPending = false; // its reply not read yet (initX11Icons) // when the lock command was last started, 0: not waiting
    void lockShown();           // the lock screen is on every monitor
    std::vector<wl_event_source *> m_signalSources;
    wl_event_source *m_clockTimer = nullptr;
    wl_event_source *m_tooltipIdle = nullptr;
};

extern Server *g_server;

} // namespace fbwl
