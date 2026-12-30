#!/bin/sh
# x11resize.sh - resizing a continuously redrawing X11 window (like Steam):
# with fluxbox' default outline resize it gets its size once on release;
# with opaqueResize it is resized live, paced, and settles (no configure
# ping-pong after the mouse button is released).
# Needs a working XWayland (skipped otherwise).
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
LOG=$FBWL_RUN/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }

geom() { $H remote _windows | awk -F'\t' '/app=animate/ {print $10}' | sed 's/geom=//'; }
. tests/lib/wait.sh
animate_windows() { $H remote _windows | grep -c 'app=animate'; }
# the window's size is sent: the last configure the X11 window got is its
# size (one may wait until the client has drawn the one before)
lastconf() { grep "x11 0x.*animate: configure" $LOG | tail -1 | awk '{print $NF}'; }
sized() { c=$($H remote _windows | awk -F'\t' '/app=animate/ {print $11}' | sed 's/client=//'); [ -n "$c" ] && [ "$(lastconf)" = "$c" ]; }

# opaqueResize: false (fluxbox' default): an outline while dragging, the
# X11 window gets the new size once, on release
CFG=$FBWL_RUN/fbwl-x11resize; rm -rf $CFG; mkdir -p $CFG
printf 'session.screen0.opaqueResize: false\n' > $CFG/init
FBWL_TRACE_X11=1 FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1
. $FBWL_RUN/fbwl-headless.env
DISPLAY=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' $LOG | head -1)
export WAYLAND_DISPLAY DISPLAY
if ! timeout 10 xwininfo -root >/dev/null 2>&1; then
    echo "skip XWayland not usable here"
    $H stop; exit 0
fi
./$B/tests/x11-animate 12 & AP=$!
wait_for 1 animate_windows >/dev/null
$H remote "MacroCmd {MoveTo 100 80} {ResizeTo 500 400}" >/dev/null; wait_until sized
G=$(geom); X=${G%%,*}; R=${G#*,}; Y=${R%%,*}; S=${G##*,}; W=${S%x*}; HH=${S#*x}
m=$(wc -l < $LOG)
I move $((X + W - 6)) $((Y + HH - 3)) \; down 1 \; move $((X + W + 100)) $((Y + HH + 60)) \; \
  move $((X + W + 200)) $((Y + HH + 120)) \; wait 1500 \; up 1 & IP=$!
sleep 0.8
check "outline: the window keeps its size while dragging" "$(geom)" "$G"
check "outline: no configures while dragging" "$(tail -n +$((m + 1)) $LOG | grep -c "animate: configure")" 0
wait $IP; sleep 0.5
check "outline: on release the window has the new size" "$([ "$(geom)" != "$G" ] && echo yes || echo no)" yes
check "outline: the X11 window got the size once" "$(tail -n +$((m + 1)) $LOG | grep -c "animate: configure")" 1
kill $AP 2>/dev/null; $H stop

# opaqueResize: true: live, paced
printf 'session.screen0.opaqueResize: true\n' > $CFG/init
FBWL_TRACE_X11=1 FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1
. $FBWL_RUN/fbwl-headless.env
DISPLAY=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' $LOG | head -1)
export WAYLAND_DISPLAY DISPLAY
./$B/tests/x11-animate 25 & AP=$!
wait_for 1 animate_windows >/dev/null
$H remote "MacroCmd {MoveTo 100 80} {ResizeTo 500 400}" >/dev/null; wait_until sized
G=$($H remote _windows | awk -F'\t' '/app=animate/ {print $10}' | sed 's/geom=//')
X=${G%%,*}; R=${G#*,}; Y=${R%%,*}; S=${G##*,}; W=${S%x*}; HH=${S#*x}
# fast drag on the right grip, like a quick resize by hand
I drag $((X + W - 6)) $((Y + HH - 3)) $((X + W - 6 + 300)) $((Y + HH - 3 + 200)); sleep 0.5
m=$(wc -l < $LOG)
sleep 2.5
n=$(tail -n +$((m + 1)) $LOG | grep -c "x11 0x.*animate: configure")
check "after the drag: no more configures while the client keeps drawing (got $n in 2.5 s)" \
      "$([ "$n" -le 1 ] && echo settled || echo "ping-pong: $n")" settled
# a 1000 Hz mouse: the motion is applied once per output frame and the
# client gets a new size only when it has drawn the previous one
G1=$($H remote _windows | awk -F'\t' '/app=animate/ {print $10}' | sed 's/geom=//')
X=${G1%%,*}; R=${G1#*,}; Y=${R%%,*}; S=${G1##*,}; W=${S%x*}; HH=${S#*x}
m=$(wc -l < $LOG)
I fastdrag $((X + W - 6)) $((Y + HH - 3)) $((X + W - 6 - 250)) $((Y + HH - 3 - 150)) 400
n=$(tail -n +$((m + 1)) $LOG | grep -c "x11 0x.*animate: configure")
check "fast drag: configures are paced (got $n for 400 motions)" \
      "$([ "$n" -ge 2 ] && [ "$n" -le 100 ] && echo paced || echo "not paced: $n")" paced
sleep 0.5
G3=$($H remote _windows | awk -F'\t' '/app=animate/ {print $10}' | sed 's/geom=//')
check "fast drag: the final size is applied" "$([ "${G3##*,}" != "${G1##*,}" ] && echo yes || echo "no: $G1 -> $G3")" yes
CS=$(tail -n +$((m + 1)) $LOG | grep "x11 0x.*animate: configure" | tail -1 | awk '{print $NF}')
C3=$($H remote _windows | awk -F'\t' '/app=animate/ {print $11}' | sed 's/client=//')
check "fast drag: the client got the final size" "$CS" "$C3"
G2=$($H remote _windows | awk -F'\t' '/app=animate/ {print $10}' | sed 's/geom=//')
check "the window got bigger" "$([ "${G2##*,}" != "${G##*,}" ] && echo yes || echo "no: $G -> $G2")" yes
kill $AP 2>/dev/null
$H stop
exit $fail
