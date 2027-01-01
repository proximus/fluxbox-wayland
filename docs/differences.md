# Differences from X11 fluxbox

Not available (yet): KDE dock apps
in the slit (`slit.acceptKdeDockapps`), WindowMaker style dock apps that
draw in an icon window (`wmclock`, most `wm*` programs).

New on Wayland: [HDR](configuration.md#hdr) for each monitor, and color
management, which X11 fluxbox does not have.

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
afterwards. `Reconfigure` does the same without running `rootCommand`.
A changed menu file or apps file needs neither (as in fluxbox): a menu
is read again when it opens, the apps file before a new window is
matched and when the Remember menu shows or changes it.
`Restart <program>` executes that program instead (another window manager,
or `Restart fluxbox-wayland` to run a newly installed version); that ends
the session's Wayland applications. Workspaces that are gone after a
change of `session.screen0.workspaces` send their windows to the last one.

Layers: the six named ones (AboveDock, Dock, Top, Normal, Bottom,
Desktop), not fluxbox' unnamed layers between them (its odd layer
numbers). `RaiseLayer N` and `LowerLayer N` count in fluxbox' numbers
(default 2: one layer) and go to the named layer they reach or pass: 1 and
2 one layer, 3 and 4 two, so `RaiseLayer 1` is above the old layer as in
fluxbox. An odd number in the apps file (`[Layer] {7}`) is the named layer
below it (Normal).
