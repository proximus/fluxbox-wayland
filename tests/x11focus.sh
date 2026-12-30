#!/bin/sh
# x11focus.sh - X11 clients that request activation on every focus-in
# (Chromium/CEF, e.g. Steam) must not end up in a focus loop.
# Needs a working XWayland (skipped otherwise).
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }

$H start >/dev/null; sleep 0.5
. $FBWL_RUN/fbwl-headless.env
DISPLAY=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' $FBWL_RUN/fbwl-headless.log | head -1)
export WAYLAND_DISPLAY DISPLAY
if ! DISPLAY=$DISPLAY timeout 10 sh -c 'xdpyinfo >/dev/null 2>&1 || xwininfo -root >/dev/null 2>&1'; then
    echo "skip XWayland not usable here"
    $H stop; exit 0
fi
# another window first (the loop shows when the X11 client gets the focus
# back and forth). Wait until it is mapped: on a slow machine it could map
# after the X11 client and take the focus from it as the newer window.
$H run foot
for i in $(seq 1 100); do
    $H remote _windows | grep -q 'app=foot' && break
    sleep 0.1
done
sleep 0.3
out=$(timeout 20 ./$B/tests/x11-focusloop 4)
echo "     $out"
n=$(echo "$out" | sed 's/focus-in events: \([0-9]*\).*/\1/')
check "Chromium-like X11 client: no focus loop (focus-in events in 4 s)" "$([ "${n:-999}" -le 5 ] && echo few || echo "loop: $n")" few
check "it got focus at all" "$([ "${n:-0}" -ge 1 ] && echo yes || echo no)" yes
# implicit grab: the window a button was pressed on gets its release, also
# when another window comes up under the pointer meanwhile (starting a game
# with Steam's Play button; Steam never saw the release and kept scrolling)
./$B/tests/x11-animate 7 below > $FBWL_RUN/fbwl-below.out & BP=$!
sleep 1.5
$H remote "MacroCmd {MoveTo 200 150} {ResizeTo 400 300}" >/dev/null; sleep 0.5
./$B/tests/x11-animate 5.5 above > $FBWL_RUN/fbwl-above.out & AP2=$!
sleep 1.5
$H remote "MacroCmd {MoveTo 200 150} {ResizeTo 400 300}" >/dev/null
$H remote "NextWindow (title=below)" >/dev/null; sleep 0.5   # "below" on top
I move 400 300 \; down 1 \; wait 1500 & IP=$!
sleep 0.8                                      # fbwl-input is up and pressed
$H remote "NextWindow (title=above)" >/dev/null              # "above" comes up under the pointer
wait $IP                                       # the virtual pointer goes: release
wait $AP2 $BP
check "the pressed window got the release" "$(cat $FBWL_RUN/fbwl-below.out)" "below presses 1 releases 1"
check "the window that came up got no half click" "$(cat $FBWL_RUN/fbwl-above.out)" "above presses 0 releases 0"
$H stop
exit $fail
