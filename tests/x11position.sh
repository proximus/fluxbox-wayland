#!/bin/sh
# x11position.sh - X11 windows that ask for a position (WM_NORMAL_HINTS
# USPosition, like "xterm -geometry +200+150", or PPosition) are put there;
# without the flag the window is placed as any other.
# Needs a working XWayland (skipped otherwise).
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
LOG=/tmp/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
# the window's position on the X11 screen
pos() { xwininfo -name "$1" 2>/dev/null | awk '/Absolute upper-left X/ {x=$NF} /Absolute upper-left Y/ {y=$NF} END {print x "," y}'; }

$H start >/dev/null 2>&1; sleep 0.5
. /tmp/fbwl-headless.env
DISPLAY=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' $LOG | head -1)
export WAYLAND_DISPLAY DISPLAY
if ! timeout 10 xwininfo -root >/dev/null 2>&1; then
    echo "skip XWayland not usable here"
    $H stop; exit 0
fi
./$B/tests/x11-position 200 150 us uspos & P1=$!
sleep 1.5
check "USPosition: the window is where it asked" "$(pos uspos)" "200,150"
./$B/tests/x11-position 320 240 p ppos & P2=$!
sleep 1.5
check "PPosition: the window is where it asked" "$(pos ppos)" "320,240"
./$B/tests/x11-position 410 330 none nopos & P3=$!
sleep 1.5
check "no position flag: placed by the window manager" "$([ "$(pos nopos)" != "410,330" ] && echo placed || echo "at its own 410,330")" placed
kill $P1 $P2 $P3 2>/dev/null
$H stop
exit $fail
