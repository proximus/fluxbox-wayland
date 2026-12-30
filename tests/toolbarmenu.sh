#!/bin/sh
# toolbarmenu.sh - the toolbar's menu (#31), like fluxbox': a right click on
# the toolbar where a tool has no menu of its own (an empty part of the
# iconbar, the clock) opens it; its entries change init and the toolbar:
# width, placement, alpha, auto raise, the iconbar's mode, options,
# alignment and pictures, the clock's 12/24 hours and format. The workspace
# name: left click the previous workspace, right click the next.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
res() { sed -n "s/^session.screen0.$1:[[:space:]]*//p" $CFG/init; }
tb() { $H remote _toolbar | tr '\t' '\n' | sed -n "s/^$1=//p"; }
ws() { $H remote _workspace | head -1 | sed 's/current=\([0-9]*\).*/\1/'; }
menu_state() { $H remote _menu; }
# 0 when the open menus have an item whose label starts with $1
no_item() { $H remote "_menuitem $1" | grep -c none; }
# the toolbar's place: x, y, w
geom() { G=$(tb geom); TX=$(echo "$G" | cut -d, -f1); TY=$(echo "$G" | cut -d, -f2); TW=$(echo "$G" | cut -d, -f3 | cut -dx -f1); }
tb_w_x() { geom; echo "$TW $TX"; }
tb_y() { geom; echo "$TY"; }
tb_h() { tb geom | cut -dx -f2; }
# right click the middle of the toolbar (the empty iconbar) and choose with keys
menu() { geom; I move $((TX + TW / 2)) $((TY + 8)) click 3; wait_for open menu_state >/dev/null; }
choose() { for k in "$@"; do I key "$k"; done; }
closed() { wait_for closed menu_state >/dev/null; }
CFG=$FBWL_RUN/fbwl-toolbarmenutest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.keyFile: %s/keys\nsession.screen0.toolbar.tools: workspacename, iconbar, clock\nsession.screen0.workspaces: 4\n' $CFG $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
wait_for 1 tb visible >/dev/null
OW=$($H remote _outputs | head -1 | cut -f2 | cut -d, -f3 | cut -dx -f1)
OH=$($H remote _outputs | head -1 | cut -f2 | cut -dx -f2)

menu
check "a right click on the empty iconbar: the toolbar menu" "$(menu_state)" open
I key Escape; closed
geom; I move $((TX + TW - 10)) $((TY + 8)) click 3
check "a right click on the clock: the toolbar menu" "$(wait_for open menu_state)" open
I key Escape; closed

# Width Percent: a number (fluxbox' IntMenuItem): the wheel over it, down
# less, up more; Left / Right while it is selected
menu
check "Width Percent: a number item, 100" "$(no_item 'Width Percent: 100')" 0
I move $($H remote '_menuitem Width Percent:') scroll 50
check "the wheel down 50 times: 50" "$(wait_for 50 res toolbar.widthPercent)" 50
check "half as wide, centred" "$(wait_for "$((OW / 2)) $((OW / 4))" tb_w_x)" "$((OW / 2)) $((OW / 4))"
I scroll -2
check "up 2: 52" "$(wait_for 52 res toolbar.widthPercent)" 52
choose w Right Right Left Left Left
check "Right, Right, Left x3: 51" "$(wait_for 51 res toolbar.widthPercent)" 51
check "its label follows" "$(wait_for 0 no_item 'Width Percent: 51')" 0
choose Escape; closed
menu; I move $($H remote '_menuitem Width Percent:') scroll -100; I key Escape; closed
check "at most 100" "$(wait_for 100 res toolbar.widthPercent)" 100
# no wheel: clicks, like fluxbox' IntMenuItem: left less, right more, fast
# clicks (within 200 ms of the one before) 5 at a time; the menu stays open.
# gap: more than 200 ms after the click before, so a click is not a fast one
gap() { sleep 0.3; }
menu; I move $($H remote '_menuitem Width Percent:') click 1
check "a left click: 99" "$(wait_for 99 res toolbar.widthPercent)" 99
check "the menu stays open" "$(menu_state)" open
gap; I click 3
check "a right click: 100 again" "$(wait_for 100 res toolbar.widthPercent)" 100
gap; I click 1 click 1
check "two fast left clicks: 1 and 5 less, 94" "$(wait_for 94 res toolbar.widthPercent)" 94
gap; I click 3; gap; I click 3
check "slow right clicks: 1 each, 96" "$(wait_for 96 res toolbar.widthPercent)" 96
I key Escape; closed
# Height: the style's height to begin with, the wheel goes on from there
H0=$(tb_h)
menu; I move $($H remote '_menuitem Height:') scroll -5
check "Height up 5: the toolbar 5 higher" "$(wait_for "$((H0 + 5))" tb_h)" "$((H0 + 5))"
HS=$(res toolbar.height)
check "in init: a height (the style's + 5)" "$([ "${HS:-0}" -gt 5 ] && echo yes)" yes
I move $($H remote '_menuitem Height from the style') click 1
check "Height from the style: 0" "$(wait_for 0 res toolbar.height)" 0
check "the style's height again" "$(wait_for "$H0" tb_h)" "$H0"
check "the number shows the style's height again" "$(wait_for 0 no_item "Height: $((HS - 5))")" 0
I key Escape; closed
# Placement > Top Center
menu; choose p Right t Return Escape
check "Placement Top Center: in init" "$(wait_for TopCenter res toolbar.placement)" TopCenter
check "at the top" "$(wait_for 0 tb_y)" 0
# Alpha: steps of 5
menu; I move $($H remote '_menuitem Alpha:') scroll 3; I key Escape; closed
check "Alpha down 3: 240" "$(wait_for 240 res toolbar.alpha)" 240
# Auto raise
menu; choose a a Return Escape
check "Auto raise: in init" "$(wait_for true res toolbar.autoRaise)" true
I move 200 300
check "auto raise: not raised with the pointer away" "$(wait_for 0 tb raised)" 0
geom; I move $((TX + 20)) $((TY + 8))
check "the pointer on it: raised" "$(wait_for 1 tb raised)" 1
I move 200 300
check "away: back" "$(wait_for 0 tb raised)" 0

# Iconbar > All Windows, the options kept; Fixed Order off; Alignment, pictures
menu; choose i Right a Return Escape
check "Iconbar > All Windows: the {static groups} kept, no pattern" "$(wait_for "{static groups}" res iconbar.mode)" "{static groups}"
menu; choose i Right f Return Escape
check "Fixed Order off" "$(wait_for "{groups}" res iconbar.mode)" "{groups}"
menu; choose i Right w w w Return Escape
check "Iconbar > Workspace" "$(wait_for "{groups} (workspace)" res iconbar.mode)" "{groups} (workspace)"
menu; choose i Right a a Right l Return Escape
check "Alignment > Left" "$(wait_for Left res iconbar.alignment)" Left
menu; choose i Right s Return Escape
check "Show Pictures off" "$(wait_for false res iconbar.usePixmap)" false

# All Windows shows the windows of the other workspaces too
. $FBWL_RUN/fbwl-headless.env
WAYLAND_DISPLAY=$WAYLAND_DISPLAY CSD_TITLE=elsewhere ./$B/tests/csd-client 60 0 & C=$!
elsewhere_focused() { $H remote _windows | grep -c 'focused=1.*title=elsewhere'; }
elsewhere_buttons() { $H remote _iconbar | cut -f1 | grep -cx elsewhere; }
buttons() { $H remote _iconbar | wc -l; }
wait_for 1 elsewhere_focused >/dev/null
$H remote "SendToWorkspace 2" >/dev/null
check "(workspace): a window on workspace 2 has no button here" "$(wait_for 0 elsewhere_buttons)" 0
menu; choose i Right a Return Escape
check "All Windows: its button is here" "$(wait_for 1 elsewhere_buttons)" 1
menu; choose i Right Return Escape
check "None: no buttons" "$(wait_for 0 buttons)" 0
kill $C 2>/dev/null; wait $C 2>/dev/null

# Clock: 12h and back, Edit Clock Format
dialog_title() { $H remote _dialog | tr '\t' '\n' | sed -n 's/^title=//p'; }
menu; choose c Right c Return Escape
check "Clock: 12h" "$(wait_for "%l:%M %p" res strftimeFormat)" "%l:%M %p"
menu; choose c Right Return Escape
check "Clock: 24h" "$(wait_for "%k:%M" res strftimeFormat)" "%k:%M"
menu; choose c Right e Return
check "Edit Clock Format: a dialog" "$(wait_for "Edit Clock Format" dialog_title)" "Edit Clock Format"
I key Control+u; I type '%a %H:%M'; I key Return
check "the new format" "$(wait_for "%a %H:%M" res strftimeFormat)" "%a %H:%M"

# the workspace name: left the previous workspace, right the next
geom; I move $((TX + 5)) $((TY + 8))
check "on workspace 1" "$(ws)" 1
I click 1
check "left click on the workspace name: the previous (4)" "$(wait_for 4 ws)" 4
I click 3
check "right click: the next (1)" "$(wait_for 1 ws)" 1
# handled when fbwl-input returns: a menu would be open already
check "no menu from it" "$(menu_state)" closed

# Tools: a tick per tool; FPS added in its place (before the clock), then
# removed again, the other tools kept
fps_text() { tb fps | sed 's/^[0-9]*/N/'; }
tools_and_fps() { echo "$(res toolbar.tools) $(tb fps)"; }
menu
I move $($H remote '_menuitem Tools'); I key Right
check "Tools: FPS not ticked" "$(wait_for 0 no_item FPS)" 0
I move $($H remote '_menuitem FPS') click 1
check "FPS added, before the clock" "$(wait_for "workspacename, iconbar, fps, clock" res toolbar.tools)" "workspacename, iconbar, fps, clock"
check "the toolbar shows it" "$(wait_for "N fps" fps_text)" "N fps"
I move $($H remote '_menuitem FPS') click 1
check "FPS removed again" "$(wait_for "workspacename, iconbar, clock " tools_and_fps)" "workspacename, iconbar, clock "
I key Escape; I key Escape

$H stop >/dev/null 2>&1
[ $fail = 0 ] && echo "all toolbar menu tests passed"
exit $fail
