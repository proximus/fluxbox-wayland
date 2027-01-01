# What fluxbox-wayland does

On Wayland the window manager *is* the display server, so fluxbox cannot be
ported by swapping its X11 calls. fluxbox-wayland is a new compositor that
reads your existing fluxbox configuration and reproduces fluxbox' behaviour
and look:

* `~/.fluxbox/init`, `keys`, `menu`, `windowmenu`, `apps`, `overlay` and
  fluxbox styles (all 30 stock styles are bundled in `data/styles`).
* Decorations like FbWinFrame: titlebar buttons from `titlebar.left/right`,
  tabs in the titlebar, handle and grips, all fluxbox texture types (the
  gradient/bevel code is taken from fluxbox' TextureRender); round corners
  (`window.roundCorners`, `menu.roundCorners`, `toolbar.shaped` or
  `toolbar.roundCorners`, and `slit.shaped`), with a radius of their own
  (`...radius`); a program's window is cut with its frame, smooth, like
  the rest; the toolbar grows as high as its corners need.
* Toolbar (workspace name/arrows, iconbar, window arrows, clock with
  `strftimeFormat`, `button.<name>` buttons with commands, spacers; at any
  of fluxbox' twelve placements, vertical at the left and right edge; `iconbar.mode` with `{static}` and `{groups}`,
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
* HDR for each monitor (10 bit PQ in BT.2020, with the Vulkan renderer) and
  color management (color-management-v1): programs say how their pictures
  are encoded and are shown that way; the desktop and SDR programs look as
  before. Adaptive sync can be kept for games only (content-type-v1, or
  the apps file's `[ContentType]`).
* X11 applications run through XWayland; Wayland protocols for panels,
  launchers, lock screens, screenshots, screen sharing, `wlr-randr`/`kanshi`
  and taskbars (layer-shell, session-lock, screencopy, output-management,
  foreign-toplevel, ...).

## The screenshots

Four of the bundled fluxbox styles: a tab group (htop and a keys file),
an X11 program through XWayland, gkrellm in the slit, the root menu and the
toolbar with workspace name, iconbar and clock.
They are made in a headless session by `scripts/screenshots.sh`, so they
show what the current code draws.
