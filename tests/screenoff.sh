#!/bin/sh
# screenoff.sh - OLED burn-in protection: the monitors go off after
# session.screen0.screenOff minutes without input and come back with the next
# input (windows stay where they were); a visible client that asks to stay on
# (idle-inhibit, video players) keeps them on, a hidden one does not; a
# fullscreen window keeps them on up to screenOffFullscreen; ScreenOff
# switches off at once and input in the next 3 s (letting go of the mouse
# or the key) does not switch on again;
# "Never" in Configuration > Display > Screen off.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
power() { $H remote _outputs | tr '\t' '\n' | sed -n 's/^power=//p'; }
geoms() { $H remote _windows | tr '\t' '\n' | grep '^geom=' | tr '\n' ' '; }
CFG=$FBWL_RUN/fbwl-screenofftest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n  [config] (Configuration)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.keyFile: %s/keys\n' $CFG $CFG > $CFG/init
# 3 s without input; fullscreen keeps it on up to 9 s
printf '! test\nsession.screen0.screenOff: 0.05\nsession.screen0.screenOffFullscreen: 0.15\n' > $CFG/init-wayland
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5
. $FBWL_RUN/fbwl-headless.env
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 & C1=$!
sleep 1; I move 900 650; G=$(geoms)
check "on at the start" "$(power)" on
sleep 4.5
check "off after the timeout without input" "$(power)" off
I move 910 660; sleep 0.5
check "the next input switches it on" "$(power)" on
check "the windows are where they were" "$(geoms)" "$G"

$H remote ScreenOff >/dev/null; sleep 0.3
check "ScreenOff: off at once" "$(power)" off
I key a; I move 905 655; sleep 1.5
check "input in the first 3 s (key, a small mouse move) does not switch on" "$(power)" off
sleep 2; I move 900 650; sleep 0.5
check "later input switches on" "$(power)" on

# a visible client asks to stay on
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 60 0 inhibit & C2=$!
sleep 1; I move 910 660; sleep 4.5
check "a visible inhibitor keeps it on" "$(power)" on
$H remote Minimize >/dev/null; sleep 4.5    # the inhibiting client is focused
check "a minimized inhibitor does not" "$(power)" off
I move 900 650; sleep 0.5
kill $C2 2>/dev/null; wait $C2 2>/dev/null

# fullscreen keeps it on up to screenOffFullscreen (9 s)
$H remote "NextWindow" >/dev/null; $H remote Fullscreen >/dev/null; sleep 0.5; I move 910 660
sleep 5
check "a fullscreen window keeps it on" "$(power)" on
sleep 6
check "but not longer than screenOffFullscreen" "$(power)" off
I move 900 650; sleep 0.5
$H remote Fullscreen >/dev/null; sleep 0.3

# Configuration > Display > Screen off > Never
$H remote RootMenu >/dev/null; sleep 0.3
# Display: Resolution, Refresh rate, Scale, Screen off, Renderer
I key c; I key Right; I key d; I key Right; I key s; I key s; I key Right; I key n; I key Return; sleep 0.3; I key Escape
check "Never saved" "$(sed -n 's/^session.screen0.screenOff:[[:space:]]*//p' $CFG/init-wayland)" 0
check "the rest of init-wayland is kept" "$(head -1 $CFG/init-wayland)" "! test"
sleep 4.5
check "Never: stays on" "$(power)" on
# exit while the screen is off and a client keeps an inhibitor: a clean
# shutdown (no wlroots assertion, no sanitizer error)
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 30 0 inhibit & C3=$!
sleep 1; $H remote ScreenOff >/dev/null; sleep 0.3
check "off with an inhibitor client connected" "$(power)" off
P=$($H pid)
$H remote Exit >/dev/null
# a slow machine (a CI runner) may need a few seconds; a hang does not end.
# A process that ended but was not reaped yet (a zombie: PID 1 of a CI
# container does not reap) has ended too.
# Only ps: kill -0 then ps raced with the reaping (kill -0 saw the zombie,
# ps then nothing, and nothing is not "Z": "running" for an ended one).
alive() { st=$(ps -o stat= -p $1 2>/dev/null | cut -c1); [ -n "$st" ] && [ "$st" != Z ]; }
for i in $(seq 1 100); do alive $P || break; sleep 0.1; done
echo "     exit took about $((i / 10)).$((i % 10)) s"
running=no
alive $P && running=yes
if [ $running = yes ]; then
    # it hangs: show where (CI runners, not reproducible elsewhere so far)
    echo "     threads of the compositor:"
    for t in /proc/$P/task/*; do echo "       $(cat $t/comm 2>/dev/null) $(cat $t/wchan 2>/dev/null)"; done
    echo "     the end of its log:"
    tail -n 25 $FBWL_RUN/fbwl-headless.log | sed 's/^/       /'
    if command -v gdb >/dev/null; then
        echo "     backtrace:"
        timeout 60 gdb -q -p $P -batch -ex "thread apply all bt" 2>&1 | grep -E "^Thread|^#" | head -60 | sed 's/^/       /'
    fi
fi
check "Exit while off: the compositor ended (within 10 s)" "$([ $running = yes ] && echo running || echo ended)" ended
check "and shut down cleanly" "$(grep -cE 'Assertion|Aborted|Segmentation|ERROR: AddressSanitizer|runtime error' $FBWL_RUN/fbwl-headless.log)" 0
kill $C1 $C3 2>/dev/null
$H stop
exit $fail
