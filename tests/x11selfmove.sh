#!/bin/sh
# x11selfmove.sh - an X11 program that moves its own undecorated window with
# the mouse (gkrellm: QueryPointer on every motion, then moves the window
# there) follows the pointer, at scale 1 and 1.25. The pointer position
# sent while the button is held is relative to where the window is now;
# relative to where it was at the press, the window ran away.
# Needs a working XWayland (skipped otherwise).
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
LOG=$FBWL_RUN/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
# pointer positions in layout coordinates (the outputs are scaled)
I() { . $FBWL_RUN/fbwl-headless.env; FBWL_INPUT_EXTENT=$($H remote _outputs | awk '{print $2}' | cut -d, -f3) \
      WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
pos() { $H remote _windows | awk -F'\t' '/app=selfmove/ {print $10}' | sed 's/geom=//' | cut -d, -f1,2; }
# within a pixel (rounding at fractional scales)
near() {
    gx=${1%,*}; gy=${1#*,}; wx=${2%,*}; wy=${2#*,}
    dx=$((gx - wx)); dy=$((gy - wy))
    [ ${dx#-} -le 1 ] && [ ${dy#-} -le 1 ] && echo "$2" || echo "$1"
}
. tests/lib/wait.sh
windows() { $H remote _windows | grep -c 'app=selfmove'; }
# what the program did: its press
did() { grep -c "^$1" $CFG/moves; }
# where the window is, within a pixel of 360,130
followed() { near "$(pos)" 360,130; }
CFG=$FBWL_RUN/fbwl-x11selfmove
for scale in 1 1.25; do
    rm -rf $CFG; mkdir -p $CFG
    : > $CFG/init
    printf 'session.screen0.scale:\t%s\n' $scale > $CFG/init-wayland
    FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1
    . $FBWL_RUN/fbwl-headless.env
    DISPLAY=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' $LOG | head -1)
    export WAYLAND_DISPLAY DISPLAY
    if ! timeout 10 xwininfo -root >/dev/null 2>&1; then
        echo "skip XWayland not usable here"
        $H stop; exit 0
    fi
    ./$B/tests/x11-selfmove > $CFG/moves & P=$!
    wait_for 1 windows >/dev/null
    $H remote "MoveTo 300 100" >/dev/null
    check "scale $scale: the window is at 300,100" "$(wait_for 300,100 pos)" "300,100"
    # press 50,50 into the window, then 6 steps of 10,5 (60,30 in all)
    I move 350 150 \; wait 200 \; down 1 \; wait 100 \; move 360 155 \; wait 50 \; move 370 160 \; wait 50 \; \
      move 380 165 \; wait 50 \; move 390 170 \; wait 50 \; move 400 175 \; wait 50 \; move 410 180 \; wait 300 \; up 1
    # the window comes there with the last motion (one that ran away from
    # the pointer passes it)
    check "scale $scale: the program got the press" "$(wait_for 1 did 'press 1')" 1
    check "scale $scale: the window followed the pointer to 360,130" "$(wait_for 360,130 followed)" "360,130"
    kill $P 2>/dev/null
    $H stop
done
exit $fail
