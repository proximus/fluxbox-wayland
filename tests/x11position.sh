#!/bin/sh
# x11position.sh - X11 windows that ask for a position (WM_NORMAL_HINTS
# USPosition, like "xterm -geometry +200+150", or PPosition) are put there;
# without the flag the window is placed as any other.
# Needs a working XWayland (skipped otherwise).
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
LOG=$FBWL_RUN/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
# the window's position on the X11 screen
pos() { xwininfo -name "$1" 2>/dev/null | awk '/Absolute upper-left X/ {x=$NF} /Absolute upper-left Y/ {y=$NF} END {print x "," y}'; }
. tests/lib/wait.sh
titled() { $H remote _windows | grep -c "title=$1"; }
# the X server has the window somewhere else than it asked: where the
# compositor placed it (that is sent to the X server after it is shown)
placed_by_us() { _p=$(pos "$1"); [ -n "$_p" ] && [ "$_p" != "," ] && [ "$_p" != "410,330" ]; }

$H start >/dev/null 2>&1
. $FBWL_RUN/fbwl-headless.env
DISPLAY=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' $LOG | head -1)
export WAYLAND_DISPLAY DISPLAY
if ! timeout 10 xwininfo -root >/dev/null 2>&1; then
    echo "skip XWayland not usable here"
    $H stop; exit 0
fi
./$B/tests/x11-position 200 150 us uspos & P1=$!
check "USPosition: the window is where it asked" "$(wait_for 200,150 pos uspos)" "200,150"
./$B/tests/x11-position 320 240 p ppos & P2=$!
check "PPosition: the window is where it asked" "$(wait_for 320,240 pos ppos)" "320,240"
./$B/tests/x11-position 410 330 none nopos & P3=$!
# shown (the compositor has it), and the X server has where it put it
wait_for 1 titled nopos >/dev/null
wait_until placed_by_us nopos
check "no position flag: placed by the window manager" "$([ "$(pos nopos)" != "410,330" ] && echo placed || echo "at its own 410,330")" placed
kill $P1 $P2 $P3 2>/dev/null
$H stop
exit $fail
