# fluxbox-wayland

The fluxbox window manager as a Wayland compositor, built on wlroots 0.19.

This is an unofficial, independent project. It is not affiliated with or
endorsed by the fluxbox developers; it reuses fluxbox' configuration
format, its styles and parts of its code (under the MIT license).

## Why

I have used fluxbox since I was a little kid and I still really love it to
this day. I couldn't find any Wayland or HDR support for fluxbox, so I tried
a couple of other window managers, but they were too fancy-pancy and I kept
going back to fluxbox. So this project brings fluxbox to Wayland instead.

## Screenshots

Four of the bundled fluxbox styles: a tab group (htop and a keys file),
an X11 program through XWayland, gkrellm in the slit, the root menu and the
toolbar with workspace name, iconbar and clock.

<table>
<tr>
<td width="50%"><a href="docs/screenshots/BlueNight.png"><img src="docs/screenshots/BlueNight.png" alt="BlueNight style" width="100%"></a></td>
<td width="50%"><a href="docs/screenshots/Emerge.png"><img src="docs/screenshots/Emerge.png" alt="Emerge style" width="100%"></a></td>
</tr>
<tr><td>BlueNight</td><td>Emerge</td></tr>
<tr>
<td width="50%"><a href="docs/screenshots/zimek_darkblue.png"><img src="docs/screenshots/zimek_darkblue.png" alt="zimek_darkblue style" width="100%"></a></td>
<td width="50%"><a href="docs/screenshots/Flux.png"><img src="docs/screenshots/Flux.png" alt="Flux style" width="100%"></a></td>
</tr>
<tr><td>zimek_darkblue</td><td>Flux</td></tr>
</table>

They are made in a headless session by `scripts/screenshots.sh`, so they
show what the current code draws.

## What it does

On Wayland the window manager *is* the display server, so fluxbox cannot be
ported by swapping its X11 calls. fluxbox-wayland is a new compositor that
reads your existing fluxbox configuration and reproduces fluxbox' behaviour
and look:

* `~/.fluxbox/init`, `keys`, `menu`, `windowmenu`, `apps`, `overlay` and
  fluxbox styles (all 30 stock styles are bundled in `data/styles`).
* Decorations like FbWinFrame: titlebar buttons from `titlebar.left/right`,
  tabs in the titlebar, handle and grips, all fluxbox texture types (the
  gradient/bevel code is taken from fluxbox' TextureRender).
* Toolbar (workspace name/arrows, iconbar, window arrows, clock with
  `strftimeFormat`; `iconbar.mode` with `{static}` and `{groups}`,
  `iconifiedPattern`, alignment Left/Right/Relative/RelativeSmart,
  `systray.pinLeft`/`pinRight` by the tray item's id or title),
  root/window/workspace/client menus, workspaces,
  layers, focus models (also `tabFocusModel`: `SloppyTabFocus` switches
  tabs by hovering them), click raise, auto raise, edge snapping, workspace
  warping, placement strategies, MRU alt-tab, key chains and key modes,
  `OnTitlebar`/`OnWindow`/... mouse bindings with `Mouse`/`Click`/`Move`/`Double`.
* Commands: about 130 fluxbox commands incl. `MacroCmd`, `ToggleCmd`, `If`,
  `ForEach`, `Delay`, client patterns.
* `fbsetbg`/`feh --bg-*` in `rootCommand` and menus set the wallpaper. A random
  picture from a folder with only subfolders (`fbsetbg -r` of a folder per
  resolution) is picked from the subfolders, like fbsetbg and feh do; with
  no pictures at all the wallpaper chosen last from the menu is used.
* X11 applications run through XWayland; Wayland protocols for panels,
  launchers, lock screens, screenshots, screen sharing, `wlr-randr`/`kanshi`
  and taskbars (layer-shell, session-lock, screencopy, output-management,
  foreign-toplevel, ...).

## Build

### Ubuntu package (recommended)

The newest build of `main` (Ubuntu 26.04, amd64), replaced by every push
whose tests pass:

```sh
wget https://github.com/proximus/fluxbox-wayland/releases/download/latest/fluxbox-wayland_latest_amd64.deb
sudo apt install ./fluxbox-wayland_latest_amd64.deb
```

Releases with a version of their own are under
[Releases](https://github.com/proximus/fluxbox-wayland/releases). To build
the package yourself:

```sh
scripts/build-deb.sh            # builds in a clean ubuntu:26.04 LXD container
sudo apt install ./dist/fluxbox-wayland_*_amd64.deb
```

The package installs next to Ubuntu's `fluxbox` package: the display
manager (GDM, ...) then offers both **Fluxbox** (X11) and **Fluxbox
(Wayland)**, and both use the same `~/.fluxbox`. A new user (no
`~/.fluxbox`) gets the default `init`, `keys` and `menu` there at the first
login, with the installed programs in the menu's Applications and a scale
that suits the monitor. Every build gets a higher
version (`<version>+gitYYYYMMDDHHMM.<commit>`, e.g. `0.2.0+git…`, the same in the CI's packages;
`scripts/deb-version.sh`), so installing a newer `.deb` is an upgrade; `sudo apt remove fluxbox-wayland` removes it again. The build only
needs LXD (`lxd init --minimal` once) and nothing else on the host.

### From source

```sh
sudo apt build-dep ./           # the build dependencies of debian/control
meson setup build
ninja -C build
ninja -C build test
sudo meson install -C build --skip-subprojects
```

wlroots is bundled (`subprojects/wlroots`: 0.19.3 with two XWayland fixes
from wlroots' master; Ubuntu 26.04's 0.19.2 lacks them, see
`subprojects/README.md`) and linked into the binary; `--skip-subprojects`
keeps its headers and library out of the installation.
`meson setup build -Dwlroots=system` builds against the system's
`wlroots-0.19` (`libwlroots-0.19-dev`) instead.

Without root, `scripts/devenv.sh` builds against debs unpacked into
`~/.local/fbwl-root` (see the script).

## Run

* From a display manager: choose the **Fluxbox (Wayland)** session.
* From a text console: `startfluxbox-wayland`.
* Nested inside an existing X11 or Wayland session: `fluxbox-wayland`.

Programs to start with the session go into `~/.fluxbox/startup-wayland`
(your X11 `startup` ends in `exec fluxbox` and X-only tools, so it is not
used). The compositor exports `WAYLAND_DISPLAY`, `DISPLAY` and
`FLUXBOX_SOCKET` to it.

`fluxbox-remote-wayland "Command"` works like fluxbox-remote (needs
`session.screen0.allowRemoteActions: true`; `_windows`, `_workspace`,
`_outputs`, `_menutree` queries always work).

`startfluxbox-wayland` writes the log of the session to
`~/.local/state/fluxbox-wayland/fluxbox-wayland.log` (the previous session's
log is kept as `fluxbox-wayland.log.old`). Programs started from the session
log there too, like `~/.xsession-errors` on X11. Pass `-log FILE` to use
another file.

## Wayland-only settings: `~/.fluxbox/init-wayland`

All settings fluxbox-wayland reads, fluxbox' and its own, with their
values and defaults: [docs/settings.md](docs/settings.md).

`init`, `keys`, `menu`, `apps` and the styles are shared with X11 fluxbox.
X11 fluxbox rewrites `init` and drops lines it does not know, so settings
that only fluxbox-wayland understands go into `~/.fluxbox/init-wayland`. It
uses the same `name: value` syntax and is read after `init` (its values
win, so it can also override shared settings for the Wayland session only).
X11 fluxbox never touches it; fluxbox-wayland only changes the line of a
setting you choose in the menu (Scale) and keeps the rest of the file.

| Setting | Default | |
|---|---|---|
| `session.screen0.resizeMargin` | `10` | invisible area in pixels around windows where the pointer resizes them, as on their border; `0` switches it off |
| `session.screen0.scale` | `1` | scale of all monitors, e.g. `1.5`; also Configuration → Display → Scale (see Scaling) |
| `session.screen0.output.<name>.mode` | | the mode of a monitor, `WIDTHxHEIGHT@HZ` (see Monitors); also Configuration → Display → Resolution / Refresh rate |
| `session.screen0.screenOff` | `10` | minutes without keyboard or mouse input until the monitors go off (decimals allowed, `0` or `never`: never); also Configuration → Display → Screen off (see OLED monitors) |
| `session.screen0.screenOffFullscreen` | `120` | minutes a visible fullscreen window (a game) keeps them on without input; `0`: does not, `always` |
| `session.renderer` | `auto` | `auto` (GLES2, software if no GPU renderer works), `gles2`, `vulkan` (experimental in wlroots) or `pixman` (software); also Configuration → Display → Renderer. Applies at the next login; one that does not work falls back to `auto`. `WLR_RENDERER` wins |
| `session.screen0.toolbar.dimAfter` / `dimLevel` | `0` / `25` | seconds without the pointer over the toolbar until it dims, and its brightness then in percent (see OLED monitors) |
| `session.lockCommand` | `swaylock -f` | the lock screen; `session.screen0.lockAfter` (minutes, `0` never) and `session.lockBeforeSleep` (`true`) say when (see Lock screen) |
| `session.screen0.menu.maxWidth` | `512` | the widest a menu column gets, in pixels; longer items (window titles) end in "…"; `0`: no limit |
| `session.bellCommand` | | a command run when a Wayland program rings the bell (foot, GTK), e.g. `paplay /usr/share/sounds/freedesktop/stereo/bell.oga`; at most every 200 ms. The window, if not focused, also wants attention |
| `session.clipboard.keep` / `primary` / `maxSize` | `true` / `false` / `32` | keep a copy of what was copied for after its program quits, also of the middle click selection, up to so many MiB per type (see Clipboard) |
| `session.keyboard.layout` / `variant` / `model` / `options` | the system's | the XKB keyboard layout, e.g. `se`, `nodeadkeys`, `pc105`, `ctrl:nocaps,compose:ralt` (see Keyboard and mouse) |
| `session.keyboard.keymapFile` | | a whole XKB keymap file instead of the layout |
| `session.keyboard.repeatRate` / `repeatDelay` | `25` / `600` | keys per second while a key is held (`0`: no repeat), and milliseconds before that starts |
| `session.pointer.accelSpeed` / `accelProfile` | the device's | pointer speed `-1` … `1`, and `adaptive` or `flat` (no acceleration) |
| `session.pointer.naturalScroll` / `leftHanded` | the device's | `true` or `false` |
| `session.touchpad.tap` / `disableWhileTyping` / `clickMethod` | `true` / `true` / the device's | tap to click, no touchpad while typing, `buttonareas` or `clickfinger`; the `session.pointer.*` settings also apply to touchpads unless `session.touchpad.*` has its own |

Example:

```
! ~/.fluxbox/init-wayland
session.screen0.resizeMargin: 16
```

Choose Reconfigure in the menu (or log in again) after changing it.

## Run dialog and text input dialogs

`Exec fbrun` (fluxbox' stock `Mod1 F2 :Exec fbrun`; also `RunDialog`)
opens a run dialog in the style's menu colours and font: type a command
line and Enter (Escape or a click outside cancels). Tab completes the
program from the `PATH`, later words and paths from the files (repeated Tab
goes through several matches), Up and Down go through the history in
`~/.fluxbox/fbrun_history` (the same file as fbrun's), and Ctrl+A, E, K, U, W
edit like in a shell. The other dialogs work the same way:
`CommandDialog` (a fluxbox command, Tab completes the command name),
`SetTitleDialog` (also the window menu's `[settitledialog]`; empty gives the
window its own title back), `SetWorkspaceNameDialog` (saved in `init`) and
`SetResourceValueDialog` (`name value`, e.g.
`session.screen0.toolbar.visible false`, saved and applied).

## Clipboard

On Wayland the clipboard belongs to the program that copied: when it quits,
what was copied is gone. fluxbox-wayland keeps a copy (as a clipboard
manager did on X11) and offers it once the clipboard is empty: copy in a
terminal, close it, paste in Firefox. This also works for X11 programs.

* Kept: the text types and one image (`image/png` if the program offers it),
  each up to `session.clipboard.maxSize` MiB (`32`); a selection with a larger
  type is not kept.
* Not kept: passwords from a password manager that marks them
  (`x-kde-passwordManagerHint`, KeePassXC), so they are gone with it or when
  it clears the clipboard.
* The middle click selection with `session.clipboard.primary: true`
  (default `false`); `session.clipboard.keep: false` keeps nothing.
* A program that clears the clipboard itself gets the kept copy back too
  (the compositor cannot tell that from quitting for X11 programs).

## Keyboard and mouse

The keyboard layout comes from `session.keyboard.*` in `init-wayland`, else
from the `XKB_DEFAULT_LAYOUT`/`_VARIANT`/`_MODEL`/`_OPTIONS` variables, else
from the system's setting that X11 would use (`/etc/default/keyboard` or
localed's `00-keyboard.conf`). Key repeat, pointer speed, acceleration,
natural scrolling and the touchpad (tap to click, disable while typing,
click method) are set in `init-wayland` too (see the table above);
`FBWL_REPEAT_RATE`, `FBWL_REPEAT_DELAY` and `FBWL_NATURAL_SCROLL` still
work when nothing is set there. Reconfigure applies changes to the
keyboards and pointers that are connected. Programs with their own virtual
keyboard (input tools, remote desktops) keep the keymap they send.

`xmodmap ~/.Xmodmap` from an X11 startup file only reaches X11 programs on
Wayland. What it is mostly used for has XKB options: `ctrl:nocaps` (Caps
Lock is Control), `caps:escape`, `ctrl:swapcaps`, `compose:ralt`,
`altwin:swap_lalt_lwin` (`man xkeyboard-config` lists them all), in
`session.keyboard.options`, comma separated. For more, a keymap of your
own: `session.keyboard.keymapFile: ~/.config/xkb/keymap.xkb` (the format
`xkbcomp` or `xkbcli compile-keymap` writes). `fluxbox-remote-wayland
_input` shows what each keyboard and pointer got.

## Monitors

Each monitor starts at its preferred resolution with the **highest refresh
rate** it offers for it: many monitors mark 60 Hz as preferred even when they
do 144 or 240 Hz. If the card, cable or link cannot drive a mode, the next
lower rate is tried. The log says which mode was chosen. Set
`FBWL_OUTPUT_MODE=preferred` (e.g. in `~/.fluxbox/startup-wayland.env`) to use
the monitor's preferred mode instead; `wlr-randr` or `kanshi` change modes at
runtime.

Configuration → Display → Resolution and Refresh rate list the monitor's
modes (with several monitors, a submenu per monitor). A new mode is applied
at once and a menu asks to keep it: unless "Keep" is chosen within 15
seconds the previous mode comes back, so a mode the monitor cannot show does
not leave a black screen. A kept mode is saved in `init-wayland`, e.g.

```
session.screen0.output.DP-1.mode: 3840x2160@240
```

and used at the next start (the refresh rate may be left out: the highest
one of that resolution). `SetOutputMode [<output>] <WxH[@Hz]>` does the same
from the keys file, e.g. `Control Mod1 F12 :SetOutputMode DP-1 3840x2160@120`.
Names of the monitors: `fluxbox-remote-wayland _outputs`.

Each monitor can have its own settings in `init-wayland`, used at the start,
when it is plugged in and on Reconfigure when they changed:

```
session.screen0.output.DP-1.mode:          3840x2160@240
session.screen0.output.DP-1.scale:         1.25
session.screen0.output.DP-1.position:      0,0
session.screen0.output.DP-1.transform:     normal
session.screen0.output.DP-1.adaptiveSync:  true
```

`DP-1` is the port (`HDMI-A-1`, `eDP-1` for a laptop's screen). Instead of
it, the monitor's own name, its model and serial number as
`fluxbox-remote-wayland _outputs` shows it (`monitor=`), follows the
monitor to another port: `session.screen0.output.AORUS_FO32U2P_23123B004321.scale`;
and the monitor on one port, for settings that differ between HDMI and
DisplayPort: `session.screen0.output.AORUS_FO32U2P_23123B004321@HDMI-A-1.mode`.
The most specific one found wins; what wlr-randr changes goes to the most
specific one that has settings, else to the port.
`scale` wins over `session.screen0.scale` (or `auto`: from the monitor's
size); `transform` is `normal`, `90`, `180`, `270` or a `flipped` one;
`adaptiveSync` is VRR, when the monitor and card can. What `wlr-randr` or
`kanshi` change is saved there too (the rest of the file is kept), so it is
still so at the next login, and Reconfigure leaves it.

## System tray

The toolbar's `systemtray` tool (in fluxbox' default `toolbar.tools`) shows
tray icons of applications using StatusNotifierItem, the D-Bus tray of KDE,
AppIndicator/Ayatana, Qt, Electron and most current applications:
fluxbox-wayland is the `org.kde.StatusNotifierWatcher` on the session bus
(or a host of another program's watcher).

* Left click activates the application (or shows its menu when it has no
  other action, like AppIndicator programs), the middle click is its
  secondary action, the right click shows its menu as a fluxbox menu, the
  wheel goes to the application (volume controls); clicks and the wheel on
  an icon are not `OnToolbar` bindings.
* Icons come from the icon theme (GNOME's `icon-theme` setting, GTK's
  `settings.ini`, or `session.iconTheme` in `init-wayland`) like in GTK:
  `-symbolic` icons in the toolbar's text colour, generic names as
  fallbacks; or as pixels from the application.
* XEmbed tray icons of X11 programs (Wine programs, old Java/Swing and
  Tk, GTK2 builds) are there too: `fluxbox-wayland-xembed`, started with
  XWayland, owns the X11 tray (`_NET_SYSTEM_TRAY_S0`) like KDE's
  `xembedsniproxy`, offers each icon as a StatusNotifierItem and sends
  clicks and the wheel back to the program (as button events: a program
  that takes only real input events does not react). It leaves the X11
  tray to another program that has it already; `FBWL_XEMBED=0` turns it off.
* `fluxbox-remote-wayland _tray` lists the items.

## Slit

X11 dock apps (programs whose window starts withdrawn, like `gkrellm -w`)
go into the slit instead of becoming windows, as in fluxbox:

* `session.screen0.slit.placement` (`TopLeft` … `RightBottom`; `Left*` and
  `Right*` stack them vertically, `Top*` and `Bottom*` horizontally),
  `.layer`, `.autoHide`, `.maxOver` (otherwise its edge is reserved, like
  the toolbar's), `.alpha` and `.onhead` from `init`; the style's `slit`,
  `slit.borderWidth`, `slit.borderColor` and `slit.bevelWidth` (the
  toolbar's texture when the style has no slit).
* The order of the dock apps is kept in `session.slitlistFile`
  (`~/.fluxbox/slitlist`, the same file as on X11); new dock apps are added
  at the end.
* A right click on the slit (its border or the gaps between dock apps)
  shows its menu, also under Configuration → Slit: placement, layer, auto
  hide, maximize over, alpha and the order of the dock apps. `OnSlit`
  mouse bindings and `ToggleSlitAbove` / `ToggleSlitHidden` work.
* `fluxbox-wayland -no-slit` manages dock apps as ordinary windows.
  Wayland programs have no dock apps (panels use layer-shell).
  `fluxbox-remote-wayland _slit` shows where the slit and its dock apps are.

## Window icons

The iconbar, the tabs (also the titlebar label of a window without tabs),
the `MenuIcon` titlebar button and the window lists of the client and
workspace menus show each window's icon, like fluxbox with
`iconbar.usePixmap`, `tabs.usePixmap` and `clientMenu.usePixmap` (all
`true` by default; `false` hides them).

* Wayland applications give theirs with xdg-toplevel-icon (an icon name of
  the icon theme or images), X11 applications with `_NET_WM_ICON`; a
  changed icon is shown at once.
* Without one, the icon of the application's desktop entry (found by its
  app id or `WM_CLASS`, also through `StartupWMClass`, snap and flatpak
  entries included), else the icon theme's icon of that name. The icon
  theme is the tray's (above).
* `fluxbox-remote-wayland _windows` says where each window's icon comes
  from (`icon=`).

## OLED monitors (burn-in)

OLED panels age where bright, static content stays on screen for hours:
the toolbar, titlebars, the wallpaper. On X11 the X server switched the
monitor off after a while (DPMS); fluxbox-wayland does it itself:

* After `session.screen0.screenOff` minutes (default 10) without keyboard
  or mouse input the monitors go off; any key, pointer movement or click
  switches them on again (only the monitors it switched off, not ones
  turned off with `wlr-randr`). Windows stay where they were.
* A visible video player that asks to keep the screen on (idle-inhibit:
  mpv, Firefox, ...) keeps it on; minimized or on another workspace it
  does not.
* Games cannot ask for that (X11 programs), so a visible fullscreen window
  keeps the screen on for up to `session.screen0.screenOffFullscreen`
  minutes (default 120) without input: spectating or a cutscene does not
  go dark, a forgotten paused game does after two hours.
* `ScreenOff` (also Configuration → Display → Screen off → Off now)
  switches off at once, e.g. `Mod4 l :ScreenOff` in the keys file; input
  in the next 3 seconds (letting go of the key or the mouse, a small
  movement) does not switch on again.
* Clients using ext-idle-notify (swayidle) are told while something keeps
  the screen on.

* The toolbar can dim while you work: after
  `session.screen0.toolbar.dimAfter` seconds (default 0, never) without
  the pointer over it, it fades towards black, to
  `session.screen0.toolbar.dimLevel` percent of its brightness (default
  25, 0 is black: the pixels are off). The pointer over it brings it back
  at once. Configuration → Toolbar → Dim when idle; both are saved in
  `init-wayland`. Windows keep their place (unlike Auto hide).

Also worth it on an OLED: let the toolbar hide itself instead (Configuration →
Toolbar → Auto hide, `session.screen0.toolbar.autoHide: true`), a dark
style, and the monitor's own protection (pixel shift, panel refresh in
standby).

## Lock screen

fluxbox-wayland starts a Wayland lock screen (ext-session-lock: `swaylock`,
`gtklock`, `hyprlock`, ...) itself; `session.lockCommand` in `init-wayland`
names it (default `swaylock -f`):

* `LockScreen` locks now, e.g. `Mod4 l :LockScreen` in the keys file;
  `loginctl lock-session` does the same (logind's Lock signal), which also
  suits a menu file shared with X11 fluxbox:
  `[exec] (Lock) {loginctl lock-session}`. logind is told whether the
  session is locked (`loginctl show-session` → `LockedHint`).
* After `session.screen0.lockAfter` minutes without input (default 0,
  never); the same rules as for switching the monitors off: a visible
  video player keeps it unlocked, a fullscreen window up to
  `screenOffFullscreen`. The monitors still go off while locked.
* Before the system sleeps (`session.lockBeforeSleep`, default true):
  logind waits until the lock screen is shown (at most 3 seconds), so the
  desktop is never seen when it wakes up.
* Configuration → Lock screen sets both and has "Lock now". The
  Configuration menu also ends with Reconfigure, to read the files again
  after editing them.
* A lock screen that dies without unlocking leaves the session locked and
  black; the next key or click starts it again. From another console:
  `WAYLAND_DISPLAY=wayland-0 swaylock`.
* `fluxbox-remote-wayland _lock` shows the state.

## Scaling

Configuration → Display → Scale (100 % to 300 %, or `session.screen0.scale` in
`init-wayland`) makes everything bigger, like a 4K monitor at 150 %. Without
a setting (or Automatic, `auto`) each monitor gets a scale from its size and
resolution: 1.25 for a 32" 4K, 1.5 for a 27" 4K, 1 for 1440p at 27" and
for monitors that do not tell their size. It works like KDE and Hyprland:

* Wayland applications draw at the scale themselves (fractional scaling),
  so they stay sharp; the titlebars, menus and toolbar are drawn at the
  monitor's resolution too.
* X11 applications are not stretched: XWayland sees the real resolution
  (a game still runs at 3840x2160), and they get `Xft.dpi` = 96 × scale
  (and `Xcursor.size`) to draw their text bigger themselves. Your
  `~/.Xresources` is loaded into XWayland first, like an X session does;
  at 100 % a `Xft.dpi` from it stays. Applications that do not use Xft.dpi
  stay small; many have their own scale setting (Steam: Settings →
  Interface). X11 applications read the DPI when they start, so restart
  them after changing the scale.

`FBWL_SCALE=1.5` in `~/.fluxbox/startup-wayland.env` overrides the setting.

## GPU support

fluxbox-wayland has no vendor specific code. It uses the standard Linux
graphics interfaces through wlroots, so it works with any GPU whose driver
supports kernel modesetting (DRM/KMS):

| GPU | Driver | Notes |
|-----|--------|-------|
| AMD | amdgpu, radeon (Mesa) | works out of the box |
| Intel | i915, xe (Mesa) | works out of the box |
| NVIDIA | proprietary (≥ 495, GBM) | needs `nvidia-drm.modeset=1` (the default since 560) |
| NVIDIA | nouveau (Mesa) | works out of the box |
| Virtual machines | virtio-gpu, vmwgfx, QXL, ... | software rendering if the VM has no 3D acceleration; with virtio-gpu (UTM, QEMU) `startfluxbox-wayland` uses a software cursor |
| No GPU / unsupported | simpledrm, efifb | software rendering |

Rendering:

* By default wlroots uses OpenGL ES 2. `WLR_RENDERER=vulkan` selects the
  Vulkan renderer, `WLR_RENDERER=pixman` forces software rendering.
* If hardware rendering cannot be started (missing or broken GPU driver, VM
  without 3D) and `WLR_RENDERER` is not set, fluxbox-wayland falls back to
  software rendering and logs a warning instead of failing to start. When
  `WLR_RENDERER` is set explicitly and does not work, it exits with an error.
* Window decorations, menus and the toolbar are drawn with cairo on the CPU,
  so they look the same on every GPU.

Driver specific tips:

* **NVIDIA proprietary:** `startfluxbox-wayland` sets `GBM_BACKEND=nvidia-drm`
  and `__GLX_VENDOR_LIBRARY_NAME=nvidia` when the driver is loaded (only if
  you have not set them yourself). Hardware cursors are used: a software
  cursor would cost a full redraw of every frame of fullscreen games. Check that
  `cat /sys/module/nvidia_drm/parameters/modeset` prints `Y`.
* **Several GPUs (laptops with hybrid graphics):** `WLR_DRM_DEVICES=/dev/dri/card1`
  selects the GPU that drives the displays (separate several with `:`).
* **Flickering, invisible or upside down cursor:** try `WLR_NO_HARDWARE_CURSORS=1`
  (set automatically for virtio-gpu).
* **Permissions:** your user needs access to the GPU, normally granted by
  logind (start from a display manager or a TTY login) or the `video` and
  `render` groups.

Put such variables in `~/.fluxbox/startup-wayland.env`, which
`startfluxbox-wayland` reads before starting the compositor.

## Differences from X11 fluxbox

Not available (yet): KDE dock apps
in the slit (`slit.acceptKdeDockapps`), WindowMaker style dock apps that
draw in an icon window (`wmclock`, most `wm*` programs),
vertical toolbars, rounded corners. HDR is the next milestone (wlroots 0.19 provides
color-management-v1).

A Wayland program may only take the focus with a token from input in a
focused program (xdg-activation: a link clicked in a terminal opens Firefox
in front); without one, and for a program's bell (xdg-system-bell), its
window wants attention like an X11 urgent window: its titlebar and iconbar
button flash (`session.screen0.demandsAttentionTimeout`) until it gets the
focus. A window on another workspace (Firefox there when the link is
clicked) wants attention instead of taking you there: its iconbar button
shows on every workspace (a click goes there) and the workspace name
flashes, its tooltip naming the window. Focus protection (`[FocusProtection]`, `SetFocusProtection`) and
`noFocusWhileTypingDelay` work as in fluxbox, for X11 and Wayland programs.

Changing the style from the menu writes `session.styleFile` to `init` like
fluxbox does; only changed lines are rewritten, the rest of the file is kept
byte for byte.

Without a `~/.fluxbox/keys` (a new user gets it written,
`data/defaults/keys`) the keys are fluxbox' stock keys file
with three changes: `Mod1 F1` starts `$FLUXBOX_TERMINAL` (default foot),
`Mod1 F2` starts `$FLUXBOX_RUN` (default: fbrun, the built-in run dialog), and
dragging a window border or the handle resizes the window
(`OnWindowBorder Move1 :StartResizing NearestCornerOrEdge`: near a corner
both width and height, elsewhere only the nearest edge) instead of moving
it; the titlebar still moves windows. Your own keys file is used unchanged;
to get the same resizing there, change its `OnWindowBorder Move1` line. The
corner area is 50 pixels or 30% of half the window size, whichever is
larger, and can be changed: `StartResizing NearestCornerOrEdge 100 40`.
(`NearestEdge` never resizes from a corner.) The pointer shows what a drag
will do.

All applications get the fluxbox frame. Applications that draw their own
titlebar (Firefox' tabs in the titlebar, GTK header bars) keep it inside
the frame, like on X11 fluxbox with gtk3-nocsd; the shadow they draw
around their window is cut off. (Started with server side decorations,
`MOZ_GTK_TITLEBAR_DECORATION=system`, Firefox froze now and then on NVIDIA,
so fluxbox-wayland does not set it.)

The Configuration menu (`[config]`) has fluxbox' Focus Model, Maximize
Options and Transparency submenus, Workspace Warping, Window Placement and
Toolbar; like fluxbox a change is saved to `init` right away. Options that
make no difference on Wayland (opaque moving/resizing) and the Tab Options
submenu are not listed. Its Display submenu has the Wayland only
settings Scale and Renderer, saved in `init-wayland`; `[scale] (label)`
puts the Scale submenu anywhere else in your menu (X11 fluxbox skips the
tag).

Resizing with the mouse: Wayland applications resize live and the frame
follows what they have drawn, so no empty frame shows around them. X11
applications (Steam, games, xterm) are resized like in fluxbox: with
`session.screen0.opaqueResize: false`, fluxbox' default, an outline shows
the new size and the window gets it on release (XWayland shows a bigger X11
window at once, empty until the application has drawn it); with `true` they
are resized live.

`Restart` (also SIGHUP, and `Restart startfluxbox` from the "Window
Managers" entry of Debian's and Ubuntu's menu) restarts fluxbox-wayland
inside the running compositor: `init`, `init-wayland`, the style, keys,
menus, apps file, toolbar and slit are read again and `rootCommand` runs
again, like after a restart on X11; the startup script does not. Every
window stays where it is, with its size, workspace, tabs and state: on
Wayland the applications would lose their connection if the compositor
itself were executed again. The apps file applies to windows opened
afterwards. `Reconfigure` does the same without running `rootCommand`
(the menu file is not reloaded automatically when it changes: choose
Reconfigure or Restart).
`Restart <program>` executes that program instead (another window manager,
or `Restart fluxbox-wayland` to run a newly installed version); that ends
the session's Wayland applications. Workspaces that are gone after a
change of `session.screen0.workspaces` send their windows to the last one.

## Debugging

* The log of the session is `~/.local/state/fluxbox-wayland/fluxbox-wayland.log`.
* `export FBWL_TRACE=xdg,x11` in `~/.fluxbox/startup-wayland.env` traces
  windows in the log, for applications that fight the window manager or
  hang: `xdg` what Wayland windows are told (configures), acknowledge,
  commit and ask for (maximize, fullscreen, move, resize); `x11` every
  request of X11 applications and every reply; `grab` interactive moves and
  resizes; `sync` each commit's explicit sync points; `all` all of them.
  (`FBWL_TRACE_X11=1`, the older name, is `x11,grab`.)
* A buffer whose explicit sync release point was never signalled is logged
  as an error (and signalled), naming its surface: such a program (Firefox
  on NVIDIA) would wait for it forever.
* `fluxbox-remote-wayland _menutree` prints the root menu as it was built
  from the menu file (and its includes), one item per line.

## Testing

Every push to GitHub builds fluxbox-wayland, runs all tests below in an
Ubuntu 26.04 container and builds the .deb (`.github/workflows/ci.yml`,
the .deb is an artifact of the run). `scripts/ci.sh` does the same on any
fresh Ubuntu 26.04, as root (e.g. `lxc launch ubuntu:26.04`); without a
`~/.fluxbox` the tests use `tests/data/fluxbox` (fluxbox' stock keys and
usual settings).

`FBWL_TEST_DIAG=1` makes tests print what they found when something they
wait for does not happen (the window's X11 state, the compositor log); the
CI sets it. `FBWL_TEST_OUTPUT_MODEL` gives outputs without a model that one (their
port as serial). `FBWL_TEST_OUTPUT_MM=WxH` gives outputs without a physical
size (the headless ones) that size in mm, for the automatic scale
(`tests/autoscale.sh`); `NORC=1 scripts/headless.sh start` starts it
without `-rc`, as a login does (`tests/newuser.sh`). `SANITIZE=1 scripts/ci.sh` runs all tests with the
AddressSanitizer/UBSan build (`build-asan`), as the CI's second test job
does. For a failing test, `scripts/ci.sh` collects the logs of all its
compositors and its screenshots in `ci-artifacts/<test>/`; on GitHub they
are an artifact of the run.

`scripts/headless.sh` runs the compositor on a virtual output (on a copy of
`~/.fluxbox`), `tests/fbwl-input` drives it with virtual pointer/keyboard and
`tests/interactive*.sh`, `tests/lifecycle.sh` are scripted scenarios.
