#!/bin/sh
# mediakeys.sh - the media keys out of the box (#61): XF86AudioPlay /
# Pause / Next / Prev / Stop, unbound, run MediaPlayPause, MediaNext,
# MediaPrevious, MediaStop for a media player over MPRIS: the one playing,
# else the one that played last. On a private session bus.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
if [ -z "$FBWL_PRIVATE_BUS" ]; then
    command -v dbus-run-session >/dev/null || { echo "skip dbus-run-session missing"; exit 0; }
    exec env FBWL_PRIVATE_BUS=1 dbus-run-session -- sh "$0" "$@"
fi
H=scripts/headless.sh
B=${BUILD:-build}
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
LOG=$FBWL_RUN/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
CFG=$FBWL_RUN/fbwl-mediakeystest
rm -rf $CFG; mkdir -p $CFG
said() { tail -n 1 $CFG/calls 2>/dev/null; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
logged() { grep -c "$1" $LOG; }
# a player is there when it has its name on the bus; a media key asks the
# players then (an answer, then the call: waited for in the checks)
on_bus() {
    dbus-send --session --print-reply --dest=org.freedesktop.DBus /org/freedesktop/DBus org.freedesktop.DBus.ListNames |
        grep -c "\"org.mpris.MediaPlayer2.$1\""
}
printf 'Mod1 F2 :Exec true\n' > $CFG/keys
printf 'session.keyFile: %s/keys\n' $CFG > $CFG/init
MPRIS=1 FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1

I key XF86AudioPlay
check "no player: said once" "$(wait_for 1 logged 'media keys: no media player (MPRIS) on the session bus')" 1

./$B/tests/mpris-player first Paused $CFG/calls & A=$!
./$B/tests/mpris-player second Playing $CFG/calls & P=$!
wait_for 1 on_bus first >/dev/null; wait_for 1 on_bus second >/dev/null
I key XF86AudioPlay
check "play/pause goes to the one playing" "$(wait_for "second PlayPause" said)" "second PlayPause"
# now both paused: the one that played last
I key XF86AudioNext
check "none playing: the one that played last" "$(wait_for "second Next" said)" "second Next"
I key XF86AudioPrev
check "previous" "$(wait_for "second Previous" said)" "second Previous"
./$B/tests/mpris-player third Playing $CFG/calls & C=$!
wait_for 1 on_bus third >/dev/null
I key XF86AudioStop
check "a new one playing gets it" "$(wait_for "third Stop" said)" "third Stop"
I key XF86AudioPause
check "the pause key: play/pause" "$(wait_for "third PlayPause" said)" "third PlayPause"

# a binding in the keys file wins
printf 'XF86AudioNext :Exec touch %s/own\n' $CFG > $CFG/keys
reconfigure
n=$(wc -l < $CFG/calls)
own() { test -f $CFG/own && echo own; }
# the binding's command has run; the players were not asked (that would
# have been at the key too)
I key XF86AudioNext; wait_for own own >/dev/null; sleep 0.3
check "the keys file's binding wins" "$(test -f $CFG/own && echo own) $(wc -l < $CFG/calls)" "own $n"
kill $A $P $C 2>/dev/null
$H stop
exit $fail
