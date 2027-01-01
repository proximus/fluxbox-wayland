#!/bin/sh
# menu.sh - menu file tags that list directories work like in fluxbox:
# [stylesdir], [stylesmenu] and [wallpapers] list the files right in the
# menu they are in, a directory that does not exist adds nothing (Ubuntu's
# stock menu has [stylesdir] (~/.fluxbox/styles) which usually is missing).
# A style chosen from the menu leaves it open, laid out in the new style.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
menu() { $H remote _menu; }

CFG=$FBWL_RUN/fbwl-menutest
rm -rf $CFG; mkdir -p $CFG/styles/Alpha $CFG/styles2 $CFG/wp/a $CFG/wp2
printf 'x\n' > $CFG/styles/Beta
printf 'x\n' > $CFG/styles/Alpha/theme.cfg
mkdir -p $CFG/styles/NotAStyle
printf 'x\n' > $CFG/styles/backup~
printf 'x\n' > $CFG/styles2/Gamma
printf 'x\n' > $CFG/wp/one.jpg
printf 'x\n' > $CFG/wp/notes.txt
printf 'x\n' > $CFG/wp/a/inner.png
printf 'x\n' > $CFG/wp2/two.png
cat > $CFG/menu <<MENU
[begin] (Test)
  [exec] (Term) {foot}
  [submenu] (Styles) {}
    [stylesdir] ($CFG/styles)
    [stylesdir] ($CFG/no-such-dir)
    [stylesmenu] {$CFG/styles2}
  [end]
  [submenu] (Wallpaper) {}
    [wallpapers] ($CFG/wp) {fbsetbg}
    [wallpapers] ($CFG/wp2)
  [end]
  [config] (Configuration)
  [submenu] (Screen) {}
    [scale] (Size)
  [end]
  [exit] (Exit)
[end]
MENU
printf 'session.menuFile: %s/menu\n' $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
T=$($H remote _menutree)
want='Term
Styles/
  Alpha
  Beta
  Gamma
Wallpaper/
  one.jpg
  two.png
Configuration/
  Focus Model/
    Click To Focus
    Mouse Focus
    Strict Mouse Focus
    --
    Click Tab Focus
    Mouse Tab Focus
    --
    Focus New Windows
    Keep Head
    Auto Raise
    Click Raises
  Maximize Options/
    Full Maximization
    Ignore Resize Increment
    Disable Moving
    Disable Resizing
  Transparency/
    Focused Window Alpha/
      100%
      90%
      80%
      70%
      60%
      50%
    Unfocused Window Alpha/
      100%
      90%
      80%
      70%
      60%
      50%
    Menu Alpha/
      100%
      90%
      80%
      70%
      60%
      50%
  Round Corners/
    Windows/
      Top Left
      Top Right
      Bottom Left
      Bottom Right
    Window Radius: 8
    Menus/
      Top Left
      Top Right
      Bottom Left
      Bottom Right
    Menu Radius: 8
    --
    Toolbar/
      Top Left
      Top Right
      Bottom Left
      Bottom Right
      --
      Shaped (away from the edges)
    Toolbar Radius: 8
    Slit/
      Top Left
      Top Right
      Bottom Left
      Bottom Right
      --
      Shaped (away from the edges)
    Slit Radius: 8
  Display/
    Resolution/
      (no modes)
    Refresh rate/
      (no modes)
    Scale/
      Automatic
      100%
      125%
      150%
      175%
      200%
      250%
      300%
    Adaptive sync/
      Off
      On
      Fullscreen only
      Fullscreen games
    HDR: not supported by this monitor
    Screen off/
      After 5 minutes
      After 10 minutes
      After 15 minutes
      After 30 minutes
      After 60 minutes
      Never
      --
      A fullscreen window keeps it on:
        No
        Up to 1 hour
        Up to 2 hours
        Up to 3 hours
        Up to 4 hours
        Always
      --
      Off now
    Allow tearing
    Renderer/
      Running: Software
      WLR_RENDERER=pixman decides
      --
      Automatic (GLES2)
      Vulkan (experimental)
      Software
      --
      Applies at the next login
  Lock screen/
    After 5 minutes
    After 10 minutes
    After 15 minutes
    After 30 minutes
    Never
    --
    Lock before sleep
    --
    Lock now
  Window Placement/
    Row Smart Placement
    Col Smart Placement
    Row Min Overlap Placement
    Col Min Overlap Placement
    Cascade Placement
    Under Mouse Placement
  Workspace Warping
  Toolbar/
    Visible
    Auto hide
    Auto raise
    Width Percent: 100
    Height: 17
    Height from the style
    Maximize Over
    Layer/
      AboveDock
      Dock
      Top
      Normal
      Bottom
      Desktop
    Placement/
      Top Left
      Top Center
      Top Right
      Left Top
      Left Center
      Left Bottom
      Right Top
      Right Center
      Right Bottom
      Bottom Left
      Bottom Center
      Bottom Right
    Alpha: 255
    Dim when idle/
      Never
      After 5 seconds
      After 10 seconds
      After 30 seconds
      After 1 minute
      --
      Brightness when dimmed:
        Black
        10%
        25%
        50%
    --
    Tools/
      Previous workspace
      Workspace name
      Next workspace
      Iconbar
      System tray
      Previous window
      Next window
      Keyboard layout
      Volume
      FPS
      Clock
    Iconbar/
      None
      Icons
      No Icons
      Workspace Icons
      Workspace No Icons
      Workspace
      All Windows
      --
      Fixed Order
      One Button per Window
      --
      Alignment/
        Left
        Relative
        Relative (Smart)
        Right
      Show Pictures
    Clock/
      Clock: 24h
      Clock: 12h
      Edit Clock Format
  Slit/
    Placement/
      Top Left
      Top Center
      Top Right
      Left Top
      Left Center
      Left Bottom
      Right Top
      Right Center
      Right Bottom
      Bottom Left
      Bottom Center
      Bottom Right
    Layer/
      AboveDock
      Dock
      Top
      Normal
      Bottom
      Desktop
    Auto hide
    Auto raise
    Maximize Over
    Alpha/
      100%
      90%
      80%
      70%
      60%
      50%
  --
  Reconfigure
Screen/
  Size/
    Automatic
    100%
    125%
    150%
    175%
    200%
    250%
    300%
Exit'
check "styles and wallpapers are listed in place, missing dirs add nothing" "$T" "$want"
[ "$T" = "$want" ] || printf '%s\n' "$T"
check "no menu errors" "$(grep -c '\] menu:' $FBWL_RUN/fbwl-headless.log)" 0

# a Configuration toggle is saved to the init file (and survives the
# reconfigure that applies it), like in fluxbox
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
# a toggle saves the setting and reconfigures (done when reloaded returns)
$H remote RootMenu >/dev/null; wait_for open menu >/dev/null
I key c; I key Right; I key w; I key w; reloaded I key Return
check "Workspace Warping toggled off and saved" \
      "$(sed -n 's/^session.screen0.workspacewarping:[[:space:]]*//p' $CFG/init)" false
reloaded I key Return
check "and on again" "$(sed -n 's/^session.screen0.workspacewarping:[[:space:]]*//p' $CFG/init)" true
check "the menu file is still in the init file" "$(grep -c '^session.menuFile:' $CFG/init)" 1
I key Escape; wait_for closed menu >/dev/null
# menus closed: a changed menu file is read on the next reconfigure
sed -i 's/\[exec\] (Term) {foot}/[exec] (Term) {foot}\n  [exec] (Added) {true}/' $CFG/menu
reconfigure
check "Reconfigure reads the changed menu" "$($H remote _menutree | sed -n 2p)" Added
# like fluxbox: a changed menu file is read again when the root menu
# opens, without Reconfigure; an [include]d file too
printf '[begin] (Changed)\n[exec] (Edited) {true}\n[include] (%s/included)\n[end]\n' $CFG > $CFG/menu.auto
printf '[exec] (From the include) {true}\n' > $CFG/included
reloaded $H remote "SetResourceValue session.menuFile $CFG/menu.auto" >/dev/null
reconfigure
check "the menu file in use" "$($H remote _menutree | tr '\n' '|')" "Edited|From the include|"
printf '[begin] (Changed)\n[exec] (Edited again) {true}\n[include] (%s/included)\n[end]\n' $CFG > $CFG/menu.auto
check "changed, not opened yet: as before" "$($H remote _menutree | head -1)" Edited
$H remote RootMenu >/dev/null; wait_for open menu >/dev/null
I key Escape; wait_for closed menu >/dev/null
check "the new entry" "$($H remote _menutree | head -1)" "Edited again"
printf '[exec] (The include changed) {true}\n' > $CFG/included
$H remote RootMenu >/dev/null; wait_for open menu >/dev/null; I key Escape; wait_for closed menu >/dev/null
check "an included file changed: read again too" "$($H remote _menutree | sed -n 2p)" "The include changed"
$H stop

# a style chosen from the menu: the menu stays open to try the next one,
# laid out in the new style as if it was opened in it (BlueNight's menu
# and Flux' differ in size)
mkdir -p $CFG/real
ln -s "$PWD/data/styles/BlueNight" "$PWD/data/styles/Flux" $CFG/real/
printf '[begin] (Real)\n  [submenu] (Styles) {}\n    [stylesdir] (%s/real)\n  [end]\n[end]\n' $CFG > $CFG/menu.real
printf 'session.menuFile: %s/menu.real\nsession.styleFile: %s/real/BlueNight\n' $CFG $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
I move 200 200
$H remote RootMenu >/dev/null; wait_for open menu >/dev/null
I key s; I key Right; I key f
before=$($H remote _menus | tr '\n' '|')
reloaded I key Return
check "a style chosen: the menu stays open" "$(menu)" open
check "the style is in use" "$(sed -n 's/^session.styleFile:[[:space:]]*//p' $CFG/init)" "$CFG/real/Flux"
after=$($H remote _menus | tr '\n' '|')
check "the menus laid out again in the new style" "$([ "$before" != "$after" ] && echo changed)" changed
check "the submenu next to its menu" "$($H remote _menus | awk -F'[, x]' 'NR==1 {r=$1+$3} NR==2 {print ($1==r) ? "yes" : "no " $1 " " r}')" yes
$H remote HideMenus >/dev/null; wait_for closed menu >/dev/null
$H remote RootMenu >/dev/null; wait_for open menu >/dev/null
I key s; I key Right
check "the same as opened in the new style" "$($H remote _menus | tr '\n' '|')" "$after"
$H remote HideMenus >/dev/null; wait_for closed menu >/dev/null
$H stop
exit $fail
