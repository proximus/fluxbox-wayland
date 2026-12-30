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
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
LOG=$FBWL_RUN/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/pulse.sh
. tests/lib/wait.sh
. tests/lib/fbwl.sh
CFG=$FBWL_RUN/fbwl-volumekeystest
rm -rf $CFG; mkdir -p $CFG
osd() { $H remote _osd | tr '\t' '\n' | sed -n "s/^$1=//p"; }
# what the compositor knows of the sound (_audio): a key changes the level
# it knows, so a level set with pactl is waited for before the next key
audio() { $H remote _audio | tr '\t' '\n' | sed -n "s/^$1=//p"; }
knows() { echo "$(audio connected) $(audio default) $(audio level)"; }
settled() { audio changing; }
pa_start $CFG/pa
pactl set-sink-volume speakers 45%
printf 'Mod1 F2 :Exec true\n' > $CFG/keys
printf 'session.keyFile: %s/keys\n' $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1
wait_for "1 speakers 45" knows >/dev/null

osd_line() { echo "$(osd shown) $(osd label) $(osd level)"; }
muted_osd() { echo "$(pa_muted speakers) $(osd muted)"; }
mic_osd() { echo "$(pa_source_muted mic) $(osd label)"; }
I key XF86AudioRaiseVolume
check "the raise volume key, unbound: +5% on the default output" "$(wait_for 50 pa_level speakers)" 50
check "the level on screen" "$(osd_line)" "1 Volume 50% 50"
I key XF86AudioLowerVolume
check "the lower volume key: -5%" "$(wait_for 45 pa_level speakers)" 45
I key XF86AudioMute
check "mute" "$(wait_for "yes 1" muted_osd)" "yes 1"
I key XF86AudioMute
check "and back" "$(wait_for "no 0" muted_osd)" "no 0"
I key XF86AudioMicMute
check "the microphone's mute" "$(wait_for "yes Microphone (muted)" mic_osd)" "yes Microphone (muted)"
I key XF86AudioMicMute; wait_for no pa_source_muted mic >/dev/null
pactl set-sink-volume speakers 98%; wait_for "1 speakers 98" knows >/dev/null
I key XF86AudioRaiseVolume
check "not above 100%" "$(wait_for 100 pa_level speakers)" 100
pactl set-default-sink headphones; pactl set-sink-volume headphones 30%
wait_for "1 headphones 30" knows >/dev/null
both() { echo "$(pa_level headphones) $(pa_level speakers)"; }
I key XF86AudioRaiseVolume
check "another default output: the keys follow it" "$(wait_for "35 100" both)" "35 100"
pactl set-default-sink speakers; wait_for "1 speakers 100" knows >/dev/null
# the level on screen goes after its time (1.5 s)
check "the level is gone after a moment" "$(wait_for 0 osd shown)" 0

# held: repeated (after the repeat delay), the changes added up
pactl set-sink-volume speakers 10%; wait_for "1 speakers 10" knows >/dev/null
repeated() { n=$(pa_level speakers); [ "$n" -ge 30 ] && echo repeats || echo "level $n"; }
I keydown XF86AudioRaiseVolume \; wait 1600 \; keyup XF86AudioRaiseVolume
check "held, the key repeats" "$(wait_for repeats repeated)" repeats
# released: once what was asked for is done, no more changes come; the
# pause is what this checks
wait_for 0 settled >/dev/null
n=$(pa_level speakers); sleep 0.5
check "released, it stops" "$(pa_level speakers)" "$n"
check "no programs started for it" "$(grep -c -E 'wpctl|pactl' $LOG)" 0

# a binding in the keys file wins: the key is handled when fbwl-input
# returns, a change of the volume would be the compositor's at once
own() { test -f $CFG/own && echo own; }
printf 'XF86AudioRaiseVolume :Exec touch %s/own\n' $CFG > $CFG/keys
reconfigure
pactl set-sink-volume speakers 45%; wait_for "1 speakers 45" knows >/dev/null
I key XF86AudioRaiseVolume
wait_for own own >/dev/null
check "the keys file's binding wins" "$(own) $(pa_level speakers) $(audio level)" "own 45 45"
# the defaults off
printf 'Mod1 F2 :Exec true\n' > $CFG/keys
printf 'session.keyFile: %s/keys\nsession.keyDefaults: false\n' $CFG > $CFG/init
reconfigure
I key XF86AudioRaiseVolume
check "session.keyDefaults false: the key does nothing" "$(pa_level speakers) $(audio level) $(audio changing)" "45 45 0"
$H stop

# the server restarts (PipeWire restarted): found again
printf 'session.keyFile: %s/keys\n' $CFG > $CFG/init
printf 'Mod1 F2 :Exec true\n' > $CFG/keys
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1
wait_for "1 speakers 45" knows >/dev/null
pa_stop
wait_for 0 audio connected >/dev/null
pa_start $CFG/pa; pactl set-sink-volume speakers 45%
wait_for "1 speakers 45" knows >/dev/null
I key XF86AudioRaiseVolume
check "the server restarted: found again" "$(wait_for 50 pa_level speakers)" 50
$H stop
pa_stop

# no server at first: said once; the keys work once there is one
# (a key without a server is said in the log when it is pressed)
said() { grep -c 'volume: no sound server' $LOG; }
export PULSE_SERVER=unix:$CFG/pa/native
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1
wait_for 0 audio connected >/dev/null
I key XF86AudioRaiseVolume; I key XF86AudioMute
check "no sound server: said once" "$(said)" 1
pa_start $CFG/pa; pactl set-sink-volume speakers 45%
wait_for "1 speakers 45" knows >/dev/null
I key XF86AudioRaiseVolume
check "and when it comes: connected, the keys work" "$(wait_for 50 pa_level speakers)" 50
$H stop
pa_stop
exit $fail
