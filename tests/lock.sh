#!/bin/sh
# lock.sh - the lock screen: session.lockCommand starts after
# session.screen0.lockAfter minutes without input (not while a visible
# video player inhibits idle), with LockScreen and before the system sleeps
# (session.lockBeforeSleep; logind's PrepareForSleep, here _sleep); a lock
# screen that dies without unlocking leaves the session locked and black,
# and the next key starts a new one; the monitors still go off while locked;
# a monitor that goes away and comes back while locked shows the lock again.
# Locked, the pointer goes to the lock screen without a move of the mouse;
# the cursor shows only while the mouse moves (the screen is alive) and goes
# 3 s after, whatever the lock screen asks (swaylock hides it).
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
lock() { $H remote _lock | tr '\t' '\n' | sed -n "s/^$1=//p"; }
cursor() { $H remote _cursor | tr '\t' '\n' | sed -n "s/^$1=//p"; }
power() { $H remote _outputs | tr '\t' '\n' | sed -n 's/^power=//p'; }
# the colour in the middle of the screen
middle() {
    . $FBWL_RUN/fbwl-headless.env
    WAYLAND_DISPLAY=$WAYLAND_DISPLAY grim -t ppm $FBWL_RUN/fbwl-lock.ppm
    python3 - $FBWL_RUN/fbwl-lock.ppm <<'PY'
import sys
data = open(sys.argv[1], 'rb').read(); parts = data.split(maxsplit=4)
W, H = int(parts[1]), int(parts[2]); px = parts[4]
i = ((H // 2) * W + W // 2) * 3
r, g, b = px[i], px[i + 1], px[i + 2]
print('blue' if b > 200 and r < 50 and g < 50 else 'green' if g > 200 and r < 50 else
      'black' if r + g + b < 30 else 'other')
PY
}
CFG=$FBWL_RUN/fbwl-locktest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n  [config] (Configuration)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.keyFile: %s/keys\n' $CFG $CFG > $CFG/init
wl() {
    printf 'session.lockCommand: %s/%s/tests/lock-client\n' "$PWD" "$B" > $CFG/init-wayland
    printf 'session.screen0.%s\n' "$@" >> $CFG/init-wayland
}
# 3 s without input; the monitors never go off (until later)
wl "lockAfter: 0.05" "screenOff: 0"
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5
. $FBWL_RUN/fbwl-headless.env
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 & C1=$!
sleep 0.5; $H remote "MacroCmd {MoveTo 0 0} {Maximize}" >/dev/null
I move 300 300; sleep 0.5
check "not locked at once" "$(lock locked)" 0
check "the window is shown" "$(middle)" green

sleep 3.5
check "locked after lockAfter without input" "$(lock locked)$(lock locker)$(lock starts)" 111
check "the lock screen on every monitor" "$(lock shown)" 1
check "it is what is shown" "$(middle)" blue
check "the pointer on the lock screen, the mouse not moved" "$(cursor focus)" lock
check "no cursor on it" "$(cursor image)" none
I move 320 320
check "the mouse moved: the cursor shows" "$(cursor image)$(cursor focus)" defaultlock
check "and goes 3 s after" "$(wait_for none cursor image)" none
pkill -USR1 -x lock-client; sleep 0.5
check "the lock screen unlocks" "$(lock locked)" 0
check "the window again" "$(middle)" green
check "the pointer back on the window" "$(cursor focus)" surface
check "a cursor again" "$(cursor image | grep -cvx none)" 1
sleep 1.5
check "and not locked again at once (the time starts at the unlock)" "$(lock locked)$(lock starts)" 01

$H remote LockScreen >/dev/null; sleep 0.8
check "LockScreen" "$(lock locked)$(lock locker)$(lock starts)" 112

# the lock screen crashes: still locked, black, a key starts a new one
pkill -KILL -x lock-client; sleep 0.5
check "a crashed lock screen: still locked" "$(lock locked)$(lock locker)" 10
check "and nothing of the session shown" "$(middle)" black
check "over the black: no cursor" "$(cursor image)" none
I move 310 310
check "the mouse moved over the black: the cursor shows" "$(cursor image)$(cursor focus)" defaultnone
check "and goes again" "$(wait_for none cursor image)" none
I key a; sleep 1
check "a key starts a new lock screen" "$(lock locked)$(lock locker)$(lock starts)" 113
pkill -USR1 -x lock-client; sleep 0.5
check "which unlocks" "$(lock locked)" 0

# a visible video player (idle inhibitor) keeps it unlocked
kill $C1 2>/dev/null; wait $C1 2>/dev/null
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 inhibit & C2=$!
sleep 0.5; I move 310 310; sleep 4
check "an idle inhibitor keeps it unlocked" "$(lock locked)$(lock starts)" 03
kill $C2 2>/dev/null; wait $C2 2>/dev/null
sleep 3.5
check "without it: locked" "$(lock locked)$(lock starts)" 14

# the monitors go off while locked too
wl "lockAfter: 0.05" "screenOff: 0.05"
$H remote Reconfigure >/dev/null; sleep 4
check "locked: the monitors still go off" "$(power)" off
I move 320 320; sleep 0.5
check "and come back on input" "$(power)" on
pkill -USR1 -x lock-client; sleep 0.5

# before the system sleeps
wl "lockAfter: 0" "screenOff: 0"
$H remote Reconfigure >/dev/null; sleep 0.5
$H remote _sleep 1 >/dev/null; sleep 0.8
check "before sleep: locked" "$(lock locked)$(lock starts)" 15
check "logged" "$(grep -c 'going to sleep, locking the screen first' $FBWL_RUN/fbwl-headless.log)" 1
$H remote _sleep 0 >/dev/null
pkill -USR1 -x lock-client; sleep 0.5
printf 'session.lockBeforeSleep: false\n' >> $CFG/init-wayland
$H remote Reconfigure >/dev/null; sleep 0.5
$H remote _sleep 1 >/dev/null; sleep 0.8
check "lockBeforeSleep false: not locked" "$(lock locked)$(lock starts)" 05
$H remote _sleep 0 >/dev/null

# logind's Lock signal (loginctl lock-session): the lock screen starts
$H remote _logindlock >/dev/null; sleep 0.8
check "loginctl lock-session: locked" "$(lock locked)$(lock starts)" 16
check "logged" "$(grep -c 'the session is to be locked (loginctl lock-session)' $FBWL_RUN/fbwl-headless.log)" 1
pkill -USR1 -x lock-client; sleep 0.5

# the monitor goes away and comes back while locked (as after a suspend):
# the lock screen loses its surface for it and makes a new one; the compositor
# stays (it aborted on a listener left on the destroyed surface), and the
# monitor shows the lock screen again, never the session
outname() { $H remote _outputs | cut -f1 | head -1; }
$H remote LockScreen >/dev/null; sleep 0.8
$H remote _headless remove "$(outname)" >/dev/null; sleep 0.5
check "locked, the monitor gone: still running" "$($H remote _ping)" pong
$H remote _headless add 1280x720 >/dev/null; sleep 1
check "the monitor back: still running and locked" "$($H remote _ping)$(lock locked)$(lock locker)" pong11
check "the lock screen on it again" "$(lock shown)$(middle)" 1blue
pkill -USR1 -x lock-client; sleep 0.5
check "which unlocks: the desktop again" "$(lock locked)$(middle)" 0other
# without a lock screen (it crashed): a monitor that comes is black at once
$H remote LockScreen >/dev/null; sleep 0.8
pkill -KILL -x lock-client; sleep 0.5
$H remote _headless remove "$(outname)" >/dev/null; sleep 0.5
$H remote _headless add 1280x720 >/dev/null; sleep 1
check "a crashed lock screen, the monitor back: black" "$(lock locked)$(lock locker)$(middle)" 10black
I key a; sleep 1
pkill -USR1 -x lock-client; sleep 0.5
check "a new lock screen unlocks" "$(lock locked)" 0

# the menu
check "Configuration > Lock screen" \
    "$($H remote _menutree | sed -n '/^  Lock screen\//,/^  [^ ]/p' | sed 's/^ *//' | grep -E '^(After 10 minutes|Never|Lock before sleep|Lock now)$' | tr '\n' ' ')" \
    "After 10 minutes Never Lock before sleep Lock now "

# a clean exit while locked
$H remote LockScreen >/dev/null; sleep 0.8
$H stop >/dev/null 2>&1; sleep 0.5
check "a clean exit while locked" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer' $FBWL_RUN/fbwl-headless.log)" 0
pkill -x lock-client 2>/dev/null
[ $fail -eq 0 ] && echo "all lock tests passed"
exit $fail
