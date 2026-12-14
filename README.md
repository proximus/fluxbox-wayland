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
  `strftimeFormat`), root/window/workspace/client menus, workspaces,
  layers, focus models, click raise, auto raise, edge snapping, workspace
  warping, placement strategies, MRU alt-tab, key chains and key modes,
  `OnTitlebar`/`OnWindow`/... mouse bindings with `Mouse`/`Click`/`Move`/`Double`.
* Commands: about 130 fluxbox commands incl. `MacroCmd`, `ToggleCmd`, `If`,
  `ForEach`, `Delay`, client patterns.
* `fbsetbg`/`feh --bg-*` in `rootCommand` and menus set the wallpaper.
* X11 applications run through XWayland; Wayland protocols for panels,
  launchers, lock screens, screenshots, screen sharing, `wlr-randr`/`kanshi`
  and taskbars (layer-shell, session-lock, screencopy, output-management,
  foreign-toplevel, ...).

## Build

```sh
sudo apt install build-essential meson ninja-build pkg-config libwlroots-0.19-dev \
    libwayland-dev wayland-protocols libxkbcommon-dev libinput-dev libpixman-1-dev \
    libdrm-dev libcairo2-dev libpango1.0-dev libgdk-pixbuf-2.0-dev libxcb1-dev \
    libxcb-icccm4-dev xwayland
meson setup build
ninja -C build
ninja -C build test
sudo ninja -C build install
```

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
`_outputs` queries always work).

### NVIDIA

The proprietary driver needs `nvidia-drm.modeset=1` (default since 560).
`startfluxbox-wayland` sets `GBM_BACKEND`/`WLR_NO_HARDWARE_CURSORS` for it.

## Differences from X11 fluxbox

Not available (yet): the slit and the system tray (Wayland has no XEmbed;
use a StatusNotifier host such as waybar), vertical toolbars, the text input
dialogs (`CommandDialog`, `SetTitleDialog`, ...), `fbrun` (use fuzzel or
similar for `Mod1 F2`), window icons in the iconbar, rounded corners. HDR is
the next milestone (wlroots 0.19 provides color-management-v1).

Changing the style from the menu writes `session.styleFile` to `init` like
fluxbox does; only changed lines are rewritten, the rest of the file is kept
byte for byte.

## Testing

`scripts/headless.sh` runs the compositor on a virtual output (on a copy of
`~/.fluxbox`), `tests/fbwl-input` drives it with virtual pointer/keyboard and
`tests/interactive*.sh`, `tests/lifecycle.sh` are scripted scenarios.
