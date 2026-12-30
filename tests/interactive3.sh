#!/bin/sh
# interactive3.sh - detach tab, window menu, close, iconbar minimize/restore.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
W() { echo "--- $1"; $H remote _windows | awk -F'\t' '{print $1, $3, $4, $5, $8, $10, $14}'; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
windows() { $H remote _windows | grep -c .; }
# input is done when fbwl-input returns (it waits for the compositor); a
# frame changes when its program has drawn the new size (drawn). gap:
# longer than session.doubleClickInterval (250 ms) after a click of the
# same button, so the next press is not taken for a double click
gap() { sleep 0.3; }

$H start >/dev/null
$H run "foot -T one"; wait_for one focused_title >/dev/null
$H run "foot -T two"; wait_for two focused_title >/dev/null
# make tabs via remote command: one and two into one group (two, focused, keeps it)
$H remote "Attach (title=one|two)" >/dev/null; drawn
W "attached 'one' into 'two' -> 2 tabs"
G=$($H remote _windows | awk -F'\t' 'NR==1{print $10}' | sed 's/geom=//')
X=$(echo $G | cut -d, -f1); Y=$(echo $G | cut -d, -f2)
# drag the right hand tab out to the empty desktop area
I keydown Control+Control_L drag $((X+600)) $((Y+10)) 1200 40 keyup Control+Control_L; drawn
W "control-dragged a tab to the desktop -> 2 windows"

# window menu on titlebar right click, then pick "Maximize" (3rd item)
G=$($H remote _windows | awk -F'\t' '/focused=1/{print $10}' | sed 's/geom=//')
X=$(echo $G | cut -d, -f1); Y=$(echo $G | cut -d, -f2)
gap; I move $((X+200)) $((Y+10)) click 3; wait_for open $H remote _menu >/dev/null
$H remote _menu
$H shot $FBWL_RUN/fbwl-wm.png
I key Down key Down key Down key Return; drawn
W "window menu -> Maximize"

# iconbar: click the focused window's icon -> minimize, click again -> restore
gap; I move 400 709 click 1; drawn
W "clicked an iconbar button"
gap; I move 400 709 click 1; drawn
W "clicked it again"

# the program closes its window when it is asked to
I key Mod1+F4; wait_for 1 windows >/dev/null
W "Mod1+F4 closes the focused window"
grep -E "ERROR" $FBWL_RUN/fbwl-headless.log | head -5
[ "$($H running)" = running ] && echo "compositor still running"
