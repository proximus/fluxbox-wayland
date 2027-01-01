# fluxbox-wayland settings

Every setting fluxbox-wayland reads, for the configuration tool (#25) and
for reference. fluxbox' own settings are in `~/.fluxbox/init`; settings
that only fluxbox-wayland knows go in `~/.fluxbox/init-wayland`, read after
`init` (its values win, so it can also override a shared setting for the
Wayland session only). Both use fluxbox' `name: value` syntax. A change
takes effect with Reconfigure (root menu, or the `Reconfigure` command)
unless noted.

`session.screen0.` is shortened to `screen0.` in the tables. Columns:
**File** where it belongs, **Type / values**, **Default** (what applies
when the line is missing), **Menu** where the Configuration menu sets it
(the menu saves to the file at once, as in fluxbox).

Keep this file in step with the code: a new setting gets a row here.

## Windows

| Setting | File | Type / values | Default | Menu | What it does |
|---|---|---|---|---|---|
| `screen0.windowPlacement` | init | `RowSmartPlacement`, `ColSmartPlacement`, `RowMinOverlapPlacement`, `ColMinOverlapPlacement`, `CascadePlacement`, `UnderMousePlacement`, `CenterPlacement` | `RowSmartPlacement` | Window Placement (not `CenterPlacement`) | where new windows go; dialogs go over their parent, a window is always kept on the screen |
| `screen0.rowPlacementDirection` | init | `LeftToRight`, `RightToLeft` | `LeftToRight` | | the order of the smart placements in a row |
| `screen0.colPlacementDirection` | init | `TopToBottom`, `BottomToTop` | `TopToBottom` | | the order in a column |
| `screen0.defaultDeco` | init | `NORMAL`, `NONE`, `BORDER`, `TAB`, `TINY`, `TOOL`, or a fluxbox decoration number | `NORMAL` | | decorations of new windows (a window with more than one tab always has a titlebar) |
| `screen0.titlebar.left` | init | buttons, space separated: `Close`, `Maximize`, `Minimize`, `Shade`, `Stick`, `MenuIcon`, `LHalf`, `RHalf` | `Stick` | | the titlebar's left buttons; `MenuIcon` shows the menu symbol and opens the window menu |
| `screen0.titlebar.right` | init | as above | `Shade Minimize Maximize Close` | | the right buttons |
| `screen0.window.focus.alpha` | init | 0 … 255 | `255` | Transparency | opacity of the focused window |
| `screen0.window.unfocus.alpha` | init | 0 … 255 | `255` | Transparency | opacity of the other windows |
| `screen0.edgeSnapThreshold` | init | pixels, 0: off | `10` | | a moved window snaps to screen edges and other windows this close |
| `screen0.opaqueResize` | init | `true`, `false` | `false` | | X11 windows resized live (`true`) or by an outline applied on release; Wayland windows always live |
| `screen0.resizeMargin` | init-wayland | pixels, 0: off | `10` | | invisible area around windows that resizes them like their border |
| `screen0.workspacewarping` | init | `true`, `false` | `true` | Workspace Warping | a window dragged across the left/right screen edge goes to the previous/next workspace and comes in from the other edge |
| `screen0.windowMenu` | init | path | `~/.fluxbox/windowmenu` | | the window menu file (`[layer]`, `[settitledialog]`, `[sendto]`, …) |
| `session.tabsAttachArea` | init | `Window`, `Titlebar` | `Window` | | where a dragged tab (StartTabbing) can be dropped to join a window |
| `session.doubleClickInterval` | init | milliseconds | `250` | | the longest time between the clicks of a double click |

## Maximizing

| Setting | File | Type / values | Default | Menu | What it does |
|---|---|---|---|---|---|
| `screen0.fullMaximization` | init | `true`, `false` | `false` | Maximize Options | maximized windows cover the toolbar and slit too |
| `screen0.maxIgnoreIncrement` | init | `true`, `false` | `true` | Maximize Options | X11 windows maximized ignore their size steps (terminals' lines) |
| `screen0.maxDisableMove` | init | `true`, `false` | `false` | Maximize Options | maximized windows cannot be moved |
| `screen0.maxDisableResize` | init | `true`, `false` | `false` | Maximize Options | maximized windows cannot be resized |

## Focus

| Setting | File | Type / values | Default | Menu | What it does |
|---|---|---|---|---|---|
| `screen0.focusModel` | init | `ClickFocus`, `MouseFocus` (or `SloppyFocus`), `StrictMouseFocus` | `ClickFocus` | Focus Model | click to focus, or the window under the pointer |
| `screen0.tabFocusModel` | init | `ClickToTabFocus`, `MouseTabFocus` (or `SloppyTabFocus`) | `ClickToTabFocus` | Focus Model | a tab is shown on a click, or when the pointer is on it |
| `screen0.focusNewWindows` | init | `true`, `false` | `true` | Focus Model | new windows get the focus |
| `screen0.focusSameHead` | init | `true`, `false` | `false` | Focus Model → Keep Head | when the focused window goes (closed, minimized, another workspace), the focus goes only to a window on the monitor with the pointer, as in fluxbox (not while a window is moved) |
| `screen0.autoRaise` | init | `true`, `false` | `true` | Focus Model | with mouse focus, the focused window is raised |
| `session.autoRaiseDelay` | init | milliseconds | `250` | | how long the pointer stays before it is raised |
| `screen0.clickRaises` | init | `true`, `false` | `true` | Focus Model | a click raises the window |
| `screen0.noFocusWhileTypingDelay` | init | milliseconds, 0: off | `0` | | a new window does not take the focus within this time after a key press (it wants attention instead) |
| `screen0.demandsAttentionTimeout` | init | milliseconds, 0: no flashing | `500` | | a window that wants attention flashes its titlebar and iconbar button at this rate until it has the focus; on another workspace also the workspace name (its tooltip says which window) |

## Tabs

| Setting | File | Type / values | Default | Menu | What it does |
|---|---|---|---|---|---|
| `screen0.tabs.usePixmap` | init | `true`, `false` | `true` | | the window's icon in its tab |
| `screen0.tabFocusModel` | init | see Focus | | | |

The line between tabs comes from the style (`window.tab.border.width`,
`window.tab.border.color`, see Styles).

## Iconbar

| Setting | File | Type / values | Default | Menu | What it does |
|---|---|---|---|---|---|
| `screen0.iconbar.mode` | init | a client pattern with `{static}` (fixed order) and `{groups}` (one button per window instead of per tab), e.g. `{static groups} (workspace)`; no pattern: all windows; `none`: no buttons | `{static groups} (workspace)` | Toolbar → Iconbar | which windows have a button and how; a window on another workspace that wants attention has one on every workspace until it has the focus |
| `screen0.iconbar.alignment` | init | `Left`, `Right`, `Relative`, `RelativeSmart` | `Relative` | Toolbar → Iconbar → Alignment | `Relative`: buttons of equal width filling the iconbar; `RelativeSmart`: widths after the titles; `Left`/`Right`: `iconWidth` wide at that side |
| `screen0.iconbar.iconWidth` | init | pixels | `128` | | button width with `Left`/`Right` |
| `screen0.iconbar.iconTextPadding` | init | pixels | `10` | | space around the title |
| `screen0.iconbar.usePixmap` | init | `true`, `false` | `true` | Toolbar → Iconbar → Show Pictures | the window's icon in its button |
| `screen0.iconbar.iconifiedPattern` | init | text with `%t` for the title | `( %t )` | | the title of a minimized window |
| `screen0.clientMenu.usePixmap` | init | `true`, `false` | `true` | | icons in the window lists (ClientMenu, workspace menu) |
| `screen0.tooltipDelay` | init | milliseconds, `-1`: never | `500` | | the whole title of a cut off iconbar button or tab after this time |

## Toolbar

A right click on the toolbar where a tool has no menu of its own (an empty part of the iconbar, the clock, the arrows) opens the toolbar menu, also Configuration → Toolbar: the settings below marked Toolbar, and the Iconbar and Clock submenus. Width Percent, Height and Alpha are numbers there, like fluxbox' IntMenuItem: the mouse wheel over them (or Left/Right) changes them, the toolbar at once. On the workspace name a left click goes to the previous workspace, a right click to the next (fluxbox).

| Setting | File | Type / values | Default | Menu | What it does |
|---|---|---|---|---|---|
| `screen0.toolbar.visible` | init | `true`, `false` | `true` | Toolbar | shown or not |
| `screen0.toolbar.tools` | init | comma separated: `prevworkspace`, `workspacename`, `nextworkspace`, `iconbar`, `systemtray`, `prevwindow`, `nextwindow`, `clock`, `volume` (fluxbox-wayland: a speaker and the default output's volume; left click: a slider (drag or click on its bar, the wheel, Up/Down; its speaker mutes); right click: a menu with the volume, mute, the microphone's mute, the output and input to use, the programs playing (each its own volume, mute and output), the mixer; the wheel over the tool changes it, middle click mutes), `fps` (fluxbox-wayland: the frames per second its monitor gets, with adaptive sync the refresh rate), `keyboardlayout` (fluxbox-wayland: the active keyboard layout; a left click its menu with the layouts and Each window its own layout, a right click the toolbar menu), `button.<name>` (a button with `toolbar.button.<name>.label`, running its `.commands`; without a label none), `spacer` (room: a share of what the iconbar gets), `spacer_N` (N pixels of room) | `prevworkspace, workspacename, nextworkspace, iconbar, systemtray, prevwindow, nextwindow, clock` | Toolbar → Tools (a tick per tool) | what is in it, in that order |
| `screen0.toolbar.button.<name>.label` | init | text | | | the `button.<name>` tool's label, e.g. `toolbar.button.term.label: Term`; its font and colours are the style's `toolbar.button.*` (else the clock's) |
| `screen0.toolbar.button.<name>.commands` | init | commands separated by `:`, one for each mouse button (the first for the left one), like fluxbox: a blank one between two `:` is none, `::` with nothing between is one separator | | | what a click on the `button.<name>` tool runs, e.g. `Exec foot : : Exec xterm` (left: foot, middle: none, right: xterm); the right button without one opens the toolbar menu |
| `screen0.toolbar.fpsFormat` | init | text, `%d` the number | `%d fps` | | the fps tool's text, e.g. `%d Hz` |
| `screen0.toolbar.volumeFormat` | init | text, `%d` the volume | `%d%%` | | the volume tool's text |
| `screen0.toolbar.volumePercent` | init-wayland | `true`, `false` | `true` | the volume menu's (right click) Show percentage | the volume tool with its percentage, or only the speaker |
| `screen0.toolbar.volumeMixer` | init | command | `pavucontrol` | | the volume menu's (right click) Mixer... |
| `screen0.toolbar.placement` | init | `TopLeft`, `TopCenter`, `TopRight`, `BottomLeft`, `BottomCenter`, `BottomRight`, `LeftTop`, `LeftCenter`, `LeftBottom`, `RightTop`, `RightCenter`, `RightBottom` | `BottomCenter` | Toolbar → Placement | where it is: the edge, then where along it; at the left and right edge it is vertical, like fluxbox' (the left one reads upwards, the right one downwards; icons stay upright) |
| `screen0.toolbar.widthPercent` | init | 1 … 100 | `100` | Toolbar → Width Percent | its length in percent of the monitor's width (vertical: of its height) |
| `screen0.toolbar.height` | init | pixels, 0: from the style | `0` | Toolbar → Height | its height |
| `screen0.toolbar.layer` | init | `AboveDock`, `Dock`, `Top`, `Normal`, `Bottom`, `Desktop` (or a fluxbox layer number) | `Dock` | Toolbar → Layer | its layer |
| `screen0.toolbar.onhead` | init | monitor number, from 1 | `1` | toolbar menu → On Head (with several monitors) | on which monitor, numbered from the left; 0 (fluxbox: across all monitors) is the first |
| `screen0.toolbar.autoHide` | init | `true`, `false` | `false` | Toolbar | hidden until the pointer touches its edge |
| `screen0.toolbar.autoRaise` | init | `true`, `false` | `false` | Toolbar | above the dock layer while the pointer is on it |
| `screen0.toolbar.maxOver` | init | `true`, `false` | `false` | Toolbar | maximized windows cover it |
| `screen0.toolbar.alpha` | init | 0 … 255 | `255` | Toolbar → Alpha | its opacity |
| `screen0.toolbar.dimAfter` | init-wayland | seconds, 0: never | `0` | Toolbar → Dim when idle | dims after this time without the pointer over it (OLED) |
| `screen0.toolbar.dimLevel` | init-wayland | percent brightness when dimmed, 0: black | `25` | Toolbar → Dim when idle | how dark |
| `screen0.strftimeFormat` | init | strftime format | `%k:%M` | Toolbar → Clock (12h/24h, Edit Clock Format) | the clock |
| `screen0.systray.pinLeft` | init | tray icon ids, comma or space separated (ids: `fluxbox-remote-wayland _trayicons`, last column) | | | these tray icons first, in this order |
| `screen0.systray.pinRight` | init | as above | | | these last |

## Slit

| Setting | File | Type / values | Default | Menu | What it does |
|---|---|---|---|---|---|
| `screen0.slit.placement` | init | `TopLeft`, `TopCenter`, `TopRight`, `LeftTop`, `LeftCenter`, `LeftBottom`, `RightTop`, `RightCenter`, `RightBottom`, `BottomLeft`, `BottomCenter`, `BottomRight` | `RightBottom` | Slit menu | where the dock apps are |
| `screen0.slit.layer` | init | as `toolbar.layer` | `Dock` | Slit menu | its layer |
| `screen0.slit.onhead` | init | monitor number, 0: the first | `0` | slit menu → On Head (with several monitors) | on which monitor, numbered from the left |
| `screen0.slit.autoHide` | init | `true`, `false` | `false` | Slit menu | hidden until the pointer touches it |
| `screen0.slit.autoRaise` | init | `true`, `false` | `false` | Slit menu | above the dock layer while the pointer is on it |
| `screen0.slit.maxOver` | init | `true`, `false` | `false` | Slit menu | maximized windows cover it |
| `screen0.slit.alpha` | init | 0 … 255 | `255` | Slit menu | its opacity |
| `session.slitlistFile` | init | path | `~/.fluxbox/slitlist` | | the order of the dock apps |

## Workspaces

| Setting | File | Type / values | Default | Menu | What it does |
|---|---|---|---|---|---|
| `screen0.workspaces` | init | number | `4` | Workspaces → New Workspace / Remove Last | how many |
| `screen0.workspaceNames` | init | names, comma separated | `Workspace 1, …` | (SetWorkspaceName) | their names |

## Menus

| Setting | File | Type / values | Default | Menu | What it does |
|---|---|---|---|---|---|
| `session.menuFile` | init | path | `~/.fluxbox/menu` | | the root menu; like fluxbox, read again when it opens after it (or a file it includes) changed, no Reconfigure needed; the window menu (`screen0.windowMenu`) too |
| `screen0.menuDelay` | init | milliseconds | `200` | | before a submenu opens under the pointer |
| `screen0.menu.alpha` | init | 0 … 255 | `255` | Transparency | menu opacity |
| `screen0.menu.maxWidth` | init-wayland | pixels, 0: no limit | `512` | | the widest a menu column gets; longer items (window titles) end in "…" |

Menu tags only fluxbox-wayland has (fluxbox on X11 skips them): `[applications] (label)` the installed programs by category (with `{inline}` the categories directly in the menu the tag is in, not in a submenu), from their desktop entries (`~/.local/share/applications`, `/usr/share/applications`, snap and flatpak), read again when a program was installed or removed and on Reconfigure; programs with `Terminal=true` run in `$FLUXBOX_TERMINAL`, else `x-terminal-emulator`. `[scale] (label)` the Scale menu.

## A new user

Started without `-rc` and a file of `init`, `keys` or `menu` missing in `~/.fluxbox`, fluxbox-wayland writes the default one there (fluxbox does the same on X11), never over a file that is there: fluxbox' keys, a root menu with Terminal, Run, Applications, Workspaces, Styles, Configuration, Scale, Lock Screen, Reconfigure and Exit, and an `init` with the common settings and a pointer to this file (`/usr/share/doc/fluxbox-wayland/settings.md`). The same defaults apply when a file cannot be read.

## Monitors, scale and rendering

| Setting | File | Type / values | Default | Menu | What it does |
|---|---|---|---|---|---|
| `screen0.scale` | init-wayland | `auto`, or a number (a monitor's own `output.<name>.scale` wins), e.g. `1`, `1.25`, `1.5`, `2` | `auto` | Display → Scale (Automatic, 100 % …) | the scale of all monitors; `auto` (or no line): each monitor its own from its size and resolution, about 110 dpi (135 on a laptop's own panel) in steps of 0.25 from 1 to 3, e.g. 1.25 for a 32" 4K, 1.5 for a 27" 4K, 1 when the monitor does not tell its size |
| `screen0.output.<name>.mode` | init-wayland | `WIDTHxHEIGHT@HZ`; `<name>` the port (`DP-1`, `HDMI-A-1`, `eDP-1`) or the monitor's own name, its model and serial number with `_` for spaces (`AORUS_FO32U2P_23123B004321`: follows the monitor to another port), or both (`AORUS_FO32U2P_23123B004321@DP-1`: HDMI and DisplayPort may need different settings); the most specific one found wins; the names in `fluxbox-remote-wayland _outputs` (`monitor=`) | the monitor's preferred | Display → Resolution / Refresh rate | a monitor's mode |
| `screen0.output.<name>.scale` | init-wayland | `auto` or a number | (`screen0.scale`) | | this monitor's own scale, wins over `screen0.scale` |
| `screen0.output.<name>.position` | init-wayland | `X,Y` (layout coordinates) | beside the others | | where it is; monitors without one go beside those with one |
| `screen0.output.<name>.transform` | init-wayland | `normal`, `90`, `180`, `270`, `flipped`, `flipped-90`, `flipped-180`, `flipped-270` | `normal` | | turned or mirrored |
| `screen0.output.<name>.adaptiveSync` | init-wayland | `fullscreen`, `auto`, `true`, `false` | `fullscreen` | Display → Adaptive sync (Off, On, Fullscreen only, Fullscreen games) | variable refresh rate (VRR/FreeSync/G-Sync), when the monitor and card can: `fullscreen` gives a fullscreen window (a game, a video) its own rate and keeps the desktop at the monitor's highest one (adaptive sync stays on, so the monitor does not go black switching it; the desktop gets a frame at every refresh, so an OLED does not flicker); `auto` the same, only for a fullscreen window that shows a game (it says so, content-type-v1: SDL 3 games; or the apps file's `[ContentType] {game}`, for X11 programs, which do not say), another one (a video, a browser, a terminal) is held steady like the desktop (a video's 24, 30 or 60 frames a second fit evenly into 240 Hz; with its own rate an OLED flickers at the low one); `true` the rate follows what is drawn everywhere. `wlr-randr --adaptive-sync` is saved as `true`/`false` |
| `screen0.output.<name>.hdr` | init-wayland | `true`, `false` | `false` | Display → HDR (with several monitors: in each monitor's submenu) | HDR: the monitor gets 10 bit PQ in BT.2020, for a monitor whose EDID says it takes them (HDR10), with the Vulkan renderer (`session.renderer: vulkan`); what is drawn in SDR (decorations, menus, the toolbar, SDR programs) is converted, its white at 203 cd/m² (ITU-R BT.2408). Why it is not on is said in the log and in the menu (`HDR: not supported by this monitor`, `HDR: needs the Vulkan renderer`); `fluxbox-remote-wayland _outputs` has `hdr=`, `hdrwant=`, `hdrcan=` and `hdrrenderer=` |
| `screen0.allowTearing` | init-wayland | `true`, `false` | `false` | Display → Allow tearing | a fullscreen game with vsync off (tearing-control-v1, also X11 games through XWayland) gets its frames shown at once instead of at the next refresh: the lowest latency, the picture may tear; only for the focused fullscreen window that asks for it |
| `session.renderer` | init-wayland | `auto`, `gles2`, `vulkan`, `pixman` | `auto` | Display → Renderer | the renderer, at the next login (`WLR_RENDERER` wins). With `vulkan` programs are offered color management (color-management-v1: mpv, games and browsers say how their pictures are encoded, an HDR video in PQ; they are shown as encoded, and HDR on an HDR monitor, `hdr`); with another renderer they are not, and draw in SDR |
| `screen0.rootCommand` | init | command | | | run at start for the wallpaper (fbsetbg and the like) |

## Screen off (OLED) and lock screen

| Setting | File | Type / values | Default | Menu | What it does |
|---|---|---|---|---|---|
| `screen0.screenOff` | init-wayland | minutes (decimals allowed), `0` or `never`: never | `10` | Display → Screen off | the monitors go off after this time without input (not while a visible video blocks it) |
| `screen0.screenOffFullscreen` | init-wayland | minutes, `0`: no longer than `screenOff`, `always`: never off | `120` | | how long a visible fullscreen window (a game) keeps them on |
| `screen0.lockAfter` | init-wayland | minutes, `0`: never | `0` | Lock screen → After … / Never | locks after this time without input |
| `session.lockCommand` | init-wayland | command | `swaylock -f` | | the lock screen |
| `session.lockBeforeSleep` | init-wayland | `true`, `false` | `true` | Lock screen → Lock before sleep | locks before the system sleeps |

## Keyboard, mouse and touchpad

All in init-wayland. Without a setting the device's or the system's value
(`/etc/default/keyboard`) applies.

| Setting | Type / values | What it does |
|---|---|---|
| `session.keyboard.layout` | XKB layout, e.g. `se`, `se,us` | keyboard layout; several: switch with the toolbar tool `keyboardlayout`, `NextKeyboardLayout` or an XKB option like `grp:alt_shift_toggle` (the same layout on all keyboards; a program's virtual keyboard keeps its own); the button's menu also adds a layout from all XKB knows (Add Layout, at most 4) and removes one |
| `session.keyboard.variant` | XKB variant, e.g. `nodeadkeys` | |
| `session.keyboard.model` | XKB model, e.g. `pc105` | |
| `session.keyboard.options` | XKB options, e.g. `ctrl:nocaps,compose:ralt` | |
| `session.keyboard.keymapFile` | path to an XKB keymap | a whole keymap instead of the above |
| `session.keyboard.repeatRate` | keys per second, 0: no repeat (default 25) | key repeat |
| `session.keyboard.repeatDelay` | milliseconds (default 600) | before the repeat starts |
| `session.keyboard.layoutPerWindow` | `true`, `false` (default `false`) | each window its own layout: set again when it gets the focus; a new window starts with the one active when it opened |
| `session.pointer.accelSpeed` | -1 … 1 | pointer speed |
| `session.pointer.accelProfile` | `adaptive`, `flat` | acceleration |
| `session.pointer.naturalScroll` | `true`, `false` | scroll direction |
| `session.pointer.leftHanded` | `true`, `false` | buttons swapped |
| `session.touchpad.tap` | `true`, `false` (default `true`) | tap to click |
| `session.touchpad.disableWhileTyping` | `true`, `false` (default `true`) | |
| `session.touchpad.clickMethod` | `buttonareas`, `clickfinger` | |
| `session.touchpad.accelSpeed` / `accelProfile` / `naturalScroll` / `leftHanded` | as for the pointer | touchpads only; without them the `session.pointer.*` values |

## Clipboard and bell

| Setting | File | Type / values | Default | What it does |
|---|---|---|---|---|
| `session.clipboard.keep` | init-wayland | `true`, `false` | `true` | keep what was copied after its program quits |
| `session.clipboard.primary` | init-wayland | `true`, `false` | `false` | also the middle click selection |
| `session.clipboard.maxSize` | init-wayland | MiB per type | `32` | a copy with a larger type is not kept |
| `session.bellCommand` | init-wayland | command | | run when a Wayland program rings the bell, at most every 200 ms (e.g. `paplay /usr/share/sounds/freedesktop/stereo/bell.oga`). With speakers in a monitor (HDMI/DisplayPort) the first sound after silence can be very quiet: PipeWire suspends the output and the monitor fades the sound in when it wakes. A WirePlumber rule keeps it open once used, `~/.config/wireplumber/wireplumber.conf.d/51-hdmi-no-suspend.conf`: `monitor.alsa.rules = [ { matches = [ { node.name = "~alsa_output.*hdmi.*" } ] actions = { update-props = { session.suspend-timeout-seconds = 0 } } } ]`, then `systemctl --user restart wireplumber` (the first sound after a login or a resume still wakes it) |

## Files and remote control

| Setting | File | Type / values | Default | What it does |
|---|---|---|---|---|
| `session.keyFile` | init | path | `~/.fluxbox/keys` | key and mouse bindings |
| `session.keyDefaults` | init | `true`, `false` | `true` | | the special keys (volume, mute, microphone mute, the media keys, brightness, browser, mail, files, calculator, screenshot, lock) work without lines in the keys file: a key the keys file does not bind runs its built-in default (below); `false`: only the keys file |
| `session.appsFile` | init | path | `~/.fluxbox/apps` | per program rules (see Apps file) |
| `session.styleFile` | init | path of a style file or directory | | the style |
| `session.styleOverlay` | init | path | `~/.fluxbox/overlay` | style keys that win over the style |
| `session.iconTheme` | init | icon theme name | the system's | window icons by name |
| `screen0.allowRemoteActions` | init | `true`, `false` | `false` | `fluxbox-remote-wayland` may run commands (queries starting with `_` always work) |

## Apps file (`~/.fluxbox/apps`)

Rules as in fluxbox: `[app] (pattern) … [end]`, with fluxbox' client
patterns (also in `NextWindow`, the iconbar mode and the like); besides
fluxbox' properties `(contenttype=game)`: what the window says it shows
(content-type-v1: `none`, `photo`, `video`, `game`; in
`fluxbox-remote-wayland _windows` as `content=`). A window gets the first
rule that matches it, also when that rule has nothing in it. The file is
read again when it has changed (as in fluxbox): before a new window is
matched and when the Remember menu shows or changes it, no Reconfigure
needed. The attributes read:

| Attribute | Values |
|---|---|
| `[Workspace]` | number, from 0 |
| `[Head]` | monitor number |
| `[Dimensions]` | `{W H}`, also in percent (`{50% 50%}`) |
| `[Position]` | `(CENTER/UPPERLEFT/…) {X Y}` |
| `[Layer]` | fluxbox layer number (`{2}` AboveDock, `{4}` Dock, `{6}` Top, `{8}` Normal, `{10}` Bottom, `{12}` Desktop) or name |
| `[Deco]` | as `defaultDeco` |
| `[Sticky]`, `[Shaded]`, `[Minimized]`, `[Fullscreen]` | `{yes}` / `{no}` |
| `[Maximized]` | `{yes}`, `{horz}`, `{vert}`, `{no}` |
| `[Alpha]` | `{focused [unfocused]}` 0 … 255 |
| `[FocusHidden]`, `[IconHidden]`, `[Hidden]` | `{yes}` / `{no}` |
| `[FocusProtection]` | `Gain`, `Refuse`, `Deny`, `Lock`, `None` (combined with spaces or commas) |
| `[Jump]` | `{yes}`: switch to its workspace |
| `[FocusNewWindow]` | `{yes}` / `{no}`: takes the focus when it opens (else `focusNewWindows` decides) |
| `[IgnoreSizeHints]` | `{yes}`: any size (the program's size steps, minimum and maximum not) |
| `[Tab]` | `{no}`: never in a tab group with another window (Ctrl+drag, `Attach`, `[group]`) |
| `[Close]` | `{yes}`: when it closes, its remembered values are saved again (Save on close) |
| `[RoundCorners]` | `{none}` (square), a radius `{8}`, corners `{TopLeft TopRight}`, or both `{TopLeft TopRight 12}`: this program's round window corners instead of the style's (what it leaves out stays the style's); for programs that draw up to their corners (a dialog's buttons), which a radius would cut into. The window menu's Remember → Round Corners writes the ones it has now |
| `[Parent]` | `{focused}` (fluxbox-wayland): the window belongs to the focused window, if that is the same program's (the same app ID), while its program names no parent itself: centred over it, on its workspace and layer, kept above it. For a program that shows a dialog without naming its parent: Firefox's second Primary Password dialog, `[app] (title=Password Required - Mozilla Firefox)` `[Parent] {focused}` |
| `[ContentType]` | `{game}`, `{video}`, `{photo}`, `{none}`: what the window shows, whatever its program says (X11 programs say nothing): `adaptiveSync auto` gives a fullscreen game its own rate. Steam's games: `[app] (class=steam_app_.*)` `[ContentType] {game}` |

`[group] (pattern) … [end]` blocks: the windows of a group become tabs
of one window.

The window menu's `[extramenus]` is fluxbox' Remember...: Workspace, Jump to workspace, Head (with more than one monitor), Dimensions, Position, Sticky, Decorations, Shaded, Minimized, Maximized, Fullscreen, Transparency, Layer, Save on close, ticked when the window's entry has it. Choosing one remembers it with the window's value now (a new entry `(name=...) (class=...)` when it has none; for an `[app]` in a `[group]`, one before the group) or forgets it (its last item forgotten, the entry goes: an empty one would still be the first that matches); Forget removes the entry. Only the lines of that entry change: comments, groups and the other entries stay as they are.

## Styles

fluxbox' style format (see fluxbox-style(5)); the overlay's keys win.
Keys fluxbox-wayland reads beyond fluxbox 1.3, or that changed:

| Key | Values | What it does |
|---|---|---|
| `window.tab.border.width` | pixels, 0: none (default 1) | the line between tabs in the titlebar (with more than one tab) |
| `window.tab.border.color` | colour | its colour; without it the window's border colour |
| `window.justify` | `left`, `center`, `right` | window titles (also in the tabs) |
| `toolbar.iconbar.focused.justify`, `toolbar.iconbar.unfocused.justify` | `left`, `center`, `right` | iconbar titles (without them `toolbar.justify`) |
| `window.menuicon.pixmap` (also `.focus`/`.unfocus`) | image | the MenuIcon button; without it the menu symbol |
| `menu.frame.justify`, `menu.title.justify` | `left`, `center`, `right` | fluxbox' own: menu entries and titles (e.g. in the overlay: all menus left aligned whatever the style) |
| `window.roundCorners` (Configuration → Round Corners sets these in the overlay, the rest of it kept) | `TopLeft`, `TopRight`, `BottomLeft`, `BottomRight` (any of them, e.g. `TopLeft TopRight`) | fluxbox' own: round window corners, the top ones where there is a titlebar, the bottom ones where there is a handle (a shaded window's too); a maximized window keeps them, a fullscreen one is square. Smooth (antialiased) instead of fluxbox' 8x8 pixel mask, about as big; a click in a cut out corner goes to what is under it |
| `window.roundCorners.radius` | pixels, 0: square (default 8, fluxbox' size) | how round the window corners are; the border follows the curve (in menus, the toolbar and the slit too). Big ones leave room: the titlebar's first and last button (and the menus' title and rows, the toolbar's end tools) move in to stay inside the curve. The program's window is cut with the frame (smooth, with the bundled wlroots' rounded clip, in all three renderers), so the bottom corners are as round as the top ones; built with the system's wlroots a corner stays in the titlebar or handle, at most as round as it is high |
| `menu.roundCorners` | the same as `window.roundCorners` | fluxbox' own: round menu corners |
| `menu.roundCorners.radius` | pixels, 0: square (default 8) | how round the menu corners are |
| `toolbar.shaped` | `true`, `false` | fluxbox' own: round toolbar corners where it stands off the screen's edges (BottomCenter: its top two; LeftTop: its bottom right) |
| `toolbar.roundCorners` | `TopLeft`, `TopRight`, `BottomLeft`, `BottomRight` (as the toolbar is on the screen) | fluxbox-wayland: which toolbar corners are round (set, it wins over `toolbar.shaped`); Configuration → Round Corners → Toolbar |
| `toolbar.roundCorners.radius` | pixels, 0: square (default 8) | how round the toolbar's corners are (also `toolbar.shaped`'s); the toolbar grows as high as the two corners at one end need (all four at 24: 48) |
| `slit.shaped` | `true`, `false` | round slit corners where it stands off the screen's edges, like the toolbar's (RightCenter: its left two). The dock apps are cut with them (gkrellm filling the slit to its edge too), smooth, the border following the curve; built with the system's wlroots only the slit's own picture is cut |
| `slit.roundCorners` | `TopLeft`, `TopRight`, `BottomLeft`, `BottomRight` (as the slit is on the screen) | fluxbox-wayland: which slit corners are round (set, it wins over `slit.shaped`), its dock apps cut with them; Configuration → Round Corners → Slit |
| `slit.roundCorners.radius` | pixels, 0: square (default 8) | how round the slit's corners are (also `slit.shaped`'s), at most half its width and height |

## Environment

Set in `~/.fluxbox/startup-wayland.env` (read before the compositor
starts). The settings above are the usual way; these override or switch
off parts of it.

| Variable | Values | What it does |
|---|---|---|
| `FBWL_SCALE` | number | the scale of all monitors, over `screen0.scale` and the monitors' own |
| `FBWL_OUTPUT_MODE` | `highest` (default), `preferred` | a monitor's mode without a setting: the preferred resolution at its highest rate, or the mode it marks as preferred |
| `FBWL_ALLOW_CSD` | set: on | programs that insist on drawing their own decorations may (else fluxbox decorates everything) |
| `FBWL_STYLES_DIR` | directory | where styles are also looked for |
| `FBWL_TRAY` | `0`: off | no system tray (StatusNotifierItem host) |
| `FBWL_XEMBED` | `0`: off | no X11 tray (fluxbox-wayland-xembed) for X11 programs' tray icons |
| `FBWL_MPRIS` | `0`: off | the media keys do not talk to media players (MPRIS) |
| `FBWL_LOGIND` | `0`: off | no logind (sleep inhibitor, lock before sleep, session lock from loginctl) |
| `FBWL_REPEAT_RATE`, `FBWL_REPEAT_DELAY`, `FBWL_NATURAL_SCROLL` | as `session.keyboard.*`, `session.pointer.naturalScroll` | when the settings do not say |
| `FBWL_TRACE` | `x11`, `xdg`, `grab`, `sync`, `frame`, `focus`, `all` (comma separated) | debugging traces in the log: X11 windows' requests and configures; Wayland windows' configures, acks, commits and requests; moves and resizes; each commit's explicit sync acquire point and its buffer's release; each late refresh while adaptive sync holds the desktop steady, and why; each focus change, the mouse buttons and what an iconbar click hit. `FBWL_TRACE_X11=1` (the older name) is `x11,grab` |
| `FBWL_KEEP_LD_PRELOAD` | `1` | keep the libraries in `LD_PRELOAD` loaded in the compositor (for debugging). Without it, the compositor starts itself again without them (they are meant for programs: gtk3-nocsd hooks into its text drawing and costs milliseconds per frame) and the programs it starts get `LD_PRELOAD` back |
| `XKB_DEFAULT_LAYOUT`, `XKB_DEFAULT_VARIANT`, `XKB_DEFAULT_MODEL`, `XKB_DEFAULT_OPTIONS` | XKB names | the keyboard when `session.keyboard.*` does not say |

## Special keys

Without lines in the keys file (`session.keyDefaults`), these keys do:

| Key | Command |
|---|---|
| `XF86AudioRaiseVolume`, `XF86AudioLowerVolume` | `SetVolume +5%`, `SetVolume -5%` |
| `XF86AudioMute` | `ToggleMute` |
| `XF86AudioMicMute` | `ToggleMicMute` |
| `XF86AudioPlay`, `XF86AudioPause` | `MediaPlayPause` |
| `XF86AudioNext`, `XF86AudioPrev`, `XF86AudioStop` | `MediaNext`, `MediaPrevious`, `MediaStop` |
| `XF86MonBrightnessUp`, `XF86MonBrightnessDown` | `SetBrightness +10%`, `SetBrightness -10%` |
| `XF86WWW`, `XF86HomePage` | `OpenDefault browser` |
| `XF86Mail` | `OpenDefault mail` |
| `XF86Explorer`, `XF86MyComputer`, `Mod4 e` (Super+E, as in GNOME and KDE; keyboards with a file manager key send it) | `OpenDefault files` |
| `XF86Calculator` | `OpenDefault calculator` |
| `Print` | `Screenshot` |
| `XF86ScreenSaver` | `LockScreen` |

The sleep and power keys are logind's (the system's HandleSuspendKey, HandlePowerKey).

A binding of the key in the keys file wins.

## Commands only fluxbox-wayland has

For key bindings and menus, besides fluxbox' commands (fluxbox-keys(5)):

| Command | What it does |
|---|---|
| `LockScreen` | starts `session.lockCommand` |
| `ScreenOff` | the monitors off until the next input |
| `RunDialog` | the run dialog (fbrun's replacement) |
| `SetVolume +5%`, `SetVolume -5%`, `SetVolume 50%` | the default output's volume, kept within 0..100 %, shown on screen; repeats while its key is held. Through the sound server (PipeWire's pipewire-pulse or PulseAudio, libpulse) |
| `ToggleMute`, `ToggleMicMute` | mute the default output / input, or unmute it |
| `SetBrightness +10%`, `SetBrightness -10%`, `SetBrightness 50%` | the brightness of the monitor under the pointer, its own (DDC/CI, with `ddcutil`: installed, and the user may use /dev/i2c-*), shown on screen; repeats while its key is held |
| `OpenDefault browser`, `mail`, `files`, `calculator` | the user's default program for web links, mail links, folders (mimeapps.list, as set in the desktop's settings or with xdg-mime), else one that handles them; the calculator: a program with Categories=Calculator |
| `Screenshot` | `flameshot gui`, else `grim` (an area with `slurp`, else the whole screen) into the pictures folder |
| `MediaPlayPause`, `MediaNext`, `MediaPrevious`, `MediaStop` | the media player playing (MPRIS: mpv, Firefox, Spotify, ...), else the one that played last |
| `SetOutputMode NAME WxH@HZ` | a monitor's mode |
| `SetFocusProtection gain\|refuse\|deny\|lock\|none` | the window's focus protection |
| `MoveTabLeft`, `MoveTabRight` | the active tab one place left or right |
| `NextKeyboardLayout`, `PrevKeyboardLayout` | the next / previous layout of `session.keyboard.layout` |
| `SetKeyboardLayout N\|NAME` | that layout: its number (1 the first) or its name (`se`, `us`) |

## fluxbox settings not read yet

fluxbox writes these to `init`; fluxbox-wayland keeps them there but does
not use them (yet):

| Setting | Why / issue |
|---|---|
| `screen0.tabs.intitlebar`, `screen0.tab.placement`, `screen0.tab.width`, `screen0.tabs.maxOver`, `session.tabPadding` | external tabs, #36 |
| `screen0.showwindowposition` | the position while moving, #39 |
| `screen0.edgeResizeSnapThreshold`, struts | #39 |
| `screen0.slit.acceptKdeDockapps` | KDE dock apps, #29 |
| `screen0.windowPlacement: AutoTabPlacement` | #36 |
| `screen0.opaqueMove` | Wayland windows always move live |
| `session.cacheLife`, `session.cacheMax`, `session.colorsPerChannel`, `session.forcePseudoTransparency`, `session.ignoreBorder`, `session.configVersion` | X11 only (pixmap cache, colour depth, pseudo transparency) |
