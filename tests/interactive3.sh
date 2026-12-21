#!/bin/sh
# interactive3.sh - detach tab, window menu, close, iconbar minimize/restore.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
W() { echo "--- $1"; $H remote _windows | awk -F'\t' '{print $1, $3, $4, $5, $8, $10, $14}'; }

$H start >/dev/null
sleep 0.5
$H run "foot -T one"; sleep 1.2
$H run "foot -T two"; sleep 1.2
# make tabs via remote command: one and two into one group (two, focused, keeps it)
$H remote "Attach (title=one|two)" >/dev/null; sleep 0.3
W "attached 'one' into 'two' -> 2 tabs"
G=$($H remote _windows | awk -F'\t' 'NR==1{print $10}' | sed 's/geom=//')
X=$(echo $G | cut -d, -f1); Y=$(echo $G | cut -d, -f2)
# drag the right hand tab out to the empty desktop area
I keydown Control+Control_L drag $((X+600)) $((Y+10)) 1200 40 keyup Control+Control_L; sleep 0.5
W "control-dragged a tab to the desktop -> 2 windows"

# window menu on titlebar right click, then pick "Maximize" (3rd item)
G=$($H remote _windows | awk -F'\t' '/focused=1/{print $10}' | sed 's/geom=//')
X=$(echo $G | cut -d, -f1); Y=$(echo $G | cut -d, -f2)
I move $((X+200)) $((Y+10)) click 3; sleep 0.4
$H remote _menu
$H shot /tmp/fbwl-wm.png
I key Down key Down key Down key Return; sleep 0.5
W "window menu -> Maximize"

# iconbar: click the focused window's icon -> minimize, click again -> restore
I move 400 709 click 1; sleep 0.4
W "clicked an iconbar button"
I move 400 709 click 1; sleep 0.4
W "clicked it again"

I key Mod1+F4; sleep 0.8
W "Mod1+F4 closes the focused window"
grep -E "ERROR" /tmp/fbwl-headless.log | head -5
pgrep -f "fluxbox-wayland -d" >/dev/null && echo "compositor still running"
