#!/bin/sh
# volumekeys.sh - the volume keys out of the box (#61), against a sound
# server of the test's own (tests/lib/pulse.sh, #71): without lines in the
# keys file, XF86AudioRaiseVolume / LowerVolume / Mute / MicMute run
# SetVolume +5% / -5%, ToggleMute, ToggleMicMute on the default output and
# input, kept within 0..100 %, and show the level (_osd). Held, the volume
# keys repeat; a binding in the keys file wins; session.keyDefaults: false
# leaves the keys alone. Without a server it is said once, and the keys
# work once one is there; when the server restarts it is found again.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
LOG=/tmp/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/pulse.sh
CFG=/tmp/fbwl-volumekeystest
rm -rf $CFG; mkdir -p $CFG
osd() { $H remote _osd | tr '\t' '\n' | sed -n "s/^$1=//p"; }
pa_start $CFG/pa
pactl set-sink-volume speakers 45%
printf 'Mod1 F2 :Exec true\n' > $CFG/keys
printf 'session.keyFile: %s/keys\n' $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1; sleep 0.8

I key XF86AudioRaiseVolume; sleep 0.4
check "the raise volume key, unbound: +5% on the default output" "$(pa_level speakers)" 50
check "the level on screen" "$(osd shown) $(osd label) $(osd level)" "1 Volume 50% 50"
I key XF86AudioLowerVolume; sleep 0.4
check "the lower volume key: -5%" "$(pa_level speakers)" 45
I key XF86AudioMute; sleep 0.4
check "mute" "$(pa_muted speakers) $(osd muted)" "yes 1"
I key XF86AudioMute; sleep 0.4
check "and back" "$(pa_muted speakers) $(osd muted)" "no 0"
I key XF86AudioMicMute; sleep 0.4
check "the microphone's mute" "$(pa_source_muted mic) $(osd label)" "yes Microphone (muted)"
I key XF86AudioMicMute; sleep 0.4
pactl set-sink-volume speakers 98%; sleep 0.3
I key XF86AudioRaiseVolume; sleep 0.4
check "not above 100%" "$(pa_level speakers)" 100
pactl set-default-sink headphones; pactl set-sink-volume headphones 30%; sleep 0.3
I key XF86AudioRaiseVolume; sleep 0.4
check "another default output: the keys follow it" "$(pa_level headphones) $(pa_level speakers)" "35 100"
pactl set-default-sink speakers; sleep 0.3
sleep 1.5
check "the level is gone after a moment" "$(osd shown)" 0

# held: repeated (after the repeat delay), the changes added up
pactl set-sink-volume speakers 10%; sleep 0.3
I keydown XF86AudioRaiseVolume \; wait 1600 \; keyup XF86AudioRaiseVolume; sleep 0.6
check "held, the key repeats" "$(n=$(pa_level speakers); [ "$n" -ge 30 ] && echo repeats || echo "level $n")" repeats
n=$(pa_level speakers); sleep 0.5
check "released, it stops" "$(pa_level speakers)" "$n"
check "no programs started for it" "$(grep -c -E 'wpctl|pactl' $LOG)" 0

# a binding in the keys file wins
printf 'XF86AudioRaiseVolume :Exec touch %s/own\n' $CFG > $CFG/keys
$H remote Reconfigure >/dev/null; sleep 0.5
pactl set-sink-volume speakers 45%; sleep 0.3
I key XF86AudioRaiseVolume; sleep 0.4
check "the keys file's binding wins" "$(test -f $CFG/own && echo own) $(pa_level speakers)" "own 45"
# the defaults off
printf 'Mod1 F2 :Exec true\n' > $CFG/keys
printf 'session.keyFile: %s/keys\nsession.keyDefaults: false\n' $CFG > $CFG/init
$H remote Reconfigure >/dev/null; sleep 0.5
I key XF86AudioRaiseVolume; sleep 0.4
check "session.keyDefaults false: the key does nothing" "$(pa_level speakers)" 45
$H stop

# the server restarts (PipeWire restarted): found again
printf 'session.keyFile: %s/keys\n' $CFG > $CFG/init
printf 'Mod1 F2 :Exec true\n' > $CFG/keys
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1; sleep 0.8
pa_stop; sleep 0.5
pa_start $CFG/pa; pactl set-sink-volume speakers 45%; sleep 2
I key XF86AudioRaiseVolume; sleep 0.4
check "the server restarted: found again" "$(pa_level speakers)" 50
$H stop
pa_stop

# no server at first: said once; the keys work once there is one
export PULSE_SERVER=unix:$CFG/pa/native
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1; sleep 0.5
I key XF86AudioRaiseVolume; I key XF86AudioMute; sleep 0.4
check "no sound server: said once" "$(grep -c 'volume: no sound server' $LOG)" 1
pa_start $CFG/pa; pactl set-sink-volume speakers 45%; sleep 1.5
I key XF86AudioRaiseVolume; sleep 0.4
check "and when it comes: connected, the keys work" "$(pa_level speakers)" 50
$H stop
pa_stop
exit $fail
