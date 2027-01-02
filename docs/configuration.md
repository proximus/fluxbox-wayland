# Configuring fluxbox-wayland

fluxbox-wayland reads your `~/.fluxbox` (`init`, `keys`, `menu`, `apps`, the
styles) like fluxbox. This page is about what is different or new on
Wayland; [settings.md](settings.md) lists every setting with its default.

## Starting a session

* From a display manager: choose the **Fluxbox (Wayland)** session.
* From a text console: `startfluxbox-wayland`.
* Nested inside an existing X11 or Wayland session: `fluxbox-wayland`.

Programs to start with the session go into `~/.fluxbox/startup-wayland`
(your X11 `startup` ends in `exec fluxbox` and X-only tools, so it is not
used). The compositor exports `WAYLAND_DISPLAY`, `DISPLAY` and
`FLUXBOX_SOCKET` to it.

`fluxbox-remote-wayland "Command"` works like fluxbox-remote (needs
`session.screen0.allowRemoteActions: true`; `_windows`, `_workspace`,
`_outputs`, `_menutree` queries always work). `fluxbox-remote-wayland
result` prints what the last command that has a result found, as
`fluxbox-remote result` does: after `ClientPatternTest (class=foot)` the
matching windows, a line each with the X11 window id (`wayland` for a
Wayland window) and the title; `0` when none matches, `-1` and the column
for a pattern that cannot be read.

`startfluxbox-wayland` writes the log of the session to
`~/.local/state/fluxbox-wayland/fluxbox-wayland.log` (the previous session's
log is kept as `fluxbox-wayland.log.old`). Programs started from the session
log there too, like `~/.xsession-errors` on X11. Pass `-log FILE` to use
another file.

## Wayland-only settings: `~/.fluxbox/init-wayland`

All settings fluxbox-wayland reads, fluxbox' and its own, with their
values and defaults: [settings.md](settings.md).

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
| `session.screen0.output.<name>.mode` | | the mode of a monitor, `WIDTHxHEIGHT@HZ` (see Monitors); also Configuration → Display → Resolution and rate |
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

Configuration → Display → Resolution and rate lists the monitor's
resolutions (the native one marked), each with the refresh rates it has, as
the monitor reports them (with several monitors, a submenu per monitor).
Rates of TV video (59.94, 29.97, 23.98 Hz) are shown with their decimals. A new mode is applied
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

## HDR

HDR is switched on for each monitor: Configuration → Display → HDR (with
several monitors, in the monitor's submenu), or in `init-wayland`:

```
session.renderer:                vulkan
session.screen0.output.DP-1.hdr: true
```

It needs a monitor that takes HDR10 (its EDID says it takes PQ and
BT.2020) and the Vulkan renderer (`session.renderer: vulkan`, used from the
next login). When one of them is missing, HDR stays off, and the menu and
the log say why: `HDR: not supported by this monitor` or
`HDR: needs the Vulkan renderer`.

With HDR on, the desktop, the decorations, the menus and SDR programs look
as before (their white is 203 cd/m²), and HDR videos and games are shown in
HDR. With the Vulkan renderer, programs are offered color management
(color-management-v1): mpv, games and browsers say how their pictures are
encoded, and they are shown that way. With HDR off, an HDR video is
converted to SDR and keeps its natural colours. `fluxbox-remote-wayland
_outputs` shows a monitor's HDR state (`hdr=`, `hdrwant=`, `hdrcan=`,
`hdrrenderer=`).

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
* The pointer goes to the lock screen at once, without a move of the
  mouse. The cursor shows only while the mouse moves, so you see the
  screen is alive, and goes 3 seconds after it stopped, so an OLED does
  not keep it lit (also over the black of a monitor without a lock
  screen).
* `fluxbox-remote-wayland _lock` shows the state, `_cursor` what the
  cursor shows (`image=`) and where the pointer is (`focus=`).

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
