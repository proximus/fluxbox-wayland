#!/bin/sh
# mediakeys.sh - the media keys out of the box (#61): XF86AudioPlay /
# Pause / Next / Prev / Stop, unbound, run MediaPlayPause, MediaNext,
# MediaPrevious, MediaStop for a media player over MPRIS: the one playing,
# else the one that played last. On a private session bus.
cd "$(dirname "$0")/.."
if [ -z "$FBWL_PRIVATE_BUS" ]; then
    command -v dbus-run-session >/dev/null || { echo "skip dbus-run-session missing"; exit 0; }
    exec env FBWL_PRIVATE_BUS=1 dbus-run-session -- sh "$0" "$@"
fi
H=scripts/headless.sh
B=${BUILD:-build}
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
LOG=/tmp/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
CFG=/tmp/fbwl-mediakeystest
rm -rf $CFG; mkdir -p $CFG
said() { tail -n 1 $CFG/calls 2>/dev/null; }
printf 'Mod1 F2 :Exec true\n' > $CFG/keys
printf 'session.keyFile: %s/keys\n' $CFG > $CFG/init
MPRIS=1 FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1; sleep 0.5

I key XF86AudioPlay; sleep 0.6
check "no player: said once" "$(grep -c 'media keys: no media player (MPRIS) on the session bus' $LOG)" 1

./$B/tests/mpris-player first Paused $CFG/calls & A=$!
./$B/tests/mpris-player second Playing $CFG/calls & P=$!
sleep 0.5
I key XF86AudioPlay; sleep 0.6
check "play/pause goes to the one playing" "$(said)" "second PlayPause"
# now both paused: the one that played last
I key XF86AudioNext; sleep 0.6
check "none playing: the one that played last" "$(said)" "second Next"
I key XF86AudioPrev; sleep 0.6
check "previous" "$(said)" "second Previous"
./$B/tests/mpris-player third Playing $CFG/calls & C=$!
sleep 0.5
I key XF86AudioStop; sleep 0.6
check "a new one playing gets it" "$(said)" "third Stop"
I key XF86AudioPause; sleep 0.6
check "the pause key: play/pause" "$(said)" "third PlayPause"

# a binding in the keys file wins
printf 'XF86AudioNext :Exec touch %s/own\n' $CFG > $CFG/keys
$H remote Reconfigure >/dev/null; sleep 0.5
n=$(wc -l < $CFG/calls)
I key XF86AudioNext; sleep 0.6
check "the keys file's binding wins" "$(test -f $CFG/own && echo own) $(wc -l < $CFG/calls)" "own $n"
kill $A $P $C 2>/dev/null
$H stop
exit $fail
