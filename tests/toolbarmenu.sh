#!/bin/sh
# toolbarmenu.sh - the toolbar's menu (#31), like fluxbox': a right click on
# the toolbar where a tool has no menu of its own (an empty part of the
# iconbar, the clock) opens it; its entries change init and the toolbar:
# width, placement, alpha, auto raise, the iconbar's mode, options,
# alignment and pictures, the clock's 12/24 hours and format. The workspace
# name: left click the previous workspace, right click the next.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
res() { sed -n "s/^session.screen0.$1:[[:space:]]*//p" $CFG/init; }
tb() { $H remote _toolbar | tr '\t' '\n' | sed -n "s/^$1=//p"; }
ws() { $H remote _workspace | head -1 | sed 's/current=\([0-9]*\).*/\1/'; }
# the toolbar's place: x, y, w
geom() { G=$(tb geom); TX=$(echo "$G" | cut -d, -f1); TY=$(echo "$G" | cut -d, -f2); TW=$(echo "$G" | cut -d, -f3 | cut -dx -f1); }
# right click the middle of the toolbar (the empty iconbar) and choose with keys
menu() { geom; I move $((TX + TW / 2)) $((TY + 8)) click 3; sleep 0.4; }
choose() { for k in "$@"; do I key "$k"; done; sleep 0.5; }
CFG=/tmp/fbwl-toolbarmenutest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.keyFile: %s/keys\nsession.screen0.toolbar.tools: workspacename, iconbar, clock\nsession.screen0.workspaces: 4\n' $CFG $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5
OW=$($H remote _outputs | head -1 | cut -f2 | cut -d, -f3 | cut -dx -f1)
OH=$($H remote _outputs | head -1 | cut -f2 | cut -dx -f2)

menu
check "a right click on the empty iconbar: the toolbar menu" "$($H remote _menu)" open
I key Escape; sleep 0.2
geom; I move $((TX + TW - 10)) $((TY + 8)) click 3; sleep 0.4
check "a right click on the clock: the toolbar menu" "$($H remote _menu)" open
I key Escape; sleep 0.2

# Width Percent > 50%
menu; choose w Right 5 Return Escape
check "Width Percent 50: in init" "$(res toolbar.widthPercent)" 50
geom
check "half as wide, centred" "$TW $TX" "$((OW / 2)) $((OW / 4))"
# Height > 30, then From the style again
H0=$(tb geom | cut -dx -f2)
menu; choose h Right 3 Return Escape
check "Height 30: in init" "$(res toolbar.height)" 30
H1=$(tb geom | cut -dx -f2)
check "the toolbar is 30 high (and its bevel)" "$([ "$H1" -ge 30 ] && [ "$H1" -le 40 ] && echo yes || echo "no ($H0 -> $H1)")" yes
menu; choose h Right Return Escape
check "Height From the style: 0" "$(res toolbar.height)" 0
check "the style's height again" "$(tb geom | cut -dx -f2)" "$H0"
# Placement > Top Center
menu; choose p Right t Return Escape
check "Placement Top Center: in init" "$(res toolbar.placement)" TopCenter
geom
check "at the top" "$TY" 0
# Alpha > 50%
menu; choose a a a Right 5 Return Escape
check "Alpha 50%" "$(res toolbar.alpha)" 127
# Auto raise
menu; choose a a Return Escape
check "Auto raise: in init" "$(res toolbar.autoRaise)" true
I move 200 300; sleep 0.3
check "auto raise: not raised with the pointer away" "$(tb raised)" 0
geom; I move $((TX + 20)) $((TY + 8)); sleep 0.3
check "the pointer on it: raised" "$(tb raised)" 1
I move 200 300; sleep 0.3
check "away: back" "$(tb raised)" 0

# Iconbar > All Windows, the options kept; Fixed Order off; Alignment, pictures
menu; choose i Right a Return Escape
check "Iconbar > All Windows: the {static groups} kept, no pattern" "$(res iconbar.mode)" "{static groups}"
menu; choose i Right f Return Escape
check "Fixed Order off" "$(res iconbar.mode)" "{groups}"
menu; choose i Right w w w Return Escape
check "Iconbar > Workspace" "$(res iconbar.mode)" "{groups} (workspace)"
menu; choose i Right a a Right l Return Escape
check "Alignment > Left" "$(res iconbar.alignment)" Left
menu; choose i Right s Return Escape
check "Show Pictures off" "$(res iconbar.usePixmap)" false

# All Windows shows the windows of the other workspaces too
. /tmp/fbwl-headless.env
WAYLAND_DISPLAY=$WAYLAND_DISPLAY CSD_TITLE=elsewhere ./$B/tests/csd-client 60 0 & C=$!
sleep 0.6; $H remote "SendToWorkspace 2" >/dev/null; sleep 0.3
check "(workspace): a window on workspace 2 has no button here" "$($H remote _iconbar | cut -f1 | grep -cx elsewhere)" 0
menu; choose i Right a Return Escape
check "All Windows: its button is here" "$($H remote _iconbar | cut -f1 | grep -cx elsewhere)" 1
menu; choose i Right Return Escape
check "None: no buttons" "$($H remote _iconbar | wc -l)" 0
kill $C 2>/dev/null; wait $C 2>/dev/null

# Clock: 12h and back, Edit Clock Format
menu; choose c Right c Return Escape
check "Clock: 12h" "$(res strftimeFormat)" "%l:%M %p"
menu; choose c Right Return Escape
check "Clock: 24h" "$(res strftimeFormat)" "%k:%M"
menu; choose c Right e Return
check "Edit Clock Format: a dialog" "$($H remote _dialog | tr '\t' '\n' | sed -n 's/^title=//p')" "Edit Clock Format"
I key Control+u; I type '%a %H:%M'; I key Return; sleep 0.5
check "the new format" "$(res strftimeFormat)" "%a %H:%M"

# the workspace name: left the previous workspace, right the next
geom; I move $((TX + 5)) $((TY + 8)); sleep 0.2
check "on workspace 1" "$(ws)" 1
I click 1; sleep 0.3
check "left click on the workspace name: the previous (4)" "$(ws)" 4
I click 3; sleep 0.3
check "right click: the next (1)" "$(ws)" 1
check "no menu from it" "$($H remote _menu)" closed

$H stop >/dev/null 2>&1
[ $fail = 0 ] && echo "all toolbar menu tests passed"
exit $fail
