#!/bin/sh
# volumetool.sh - the toolbar's volume tool (#66), against a sound server
# of the test's own (tests/lib/pulse.sh: PulseAudio with the outputs
# Speakers and Headphones and the input Microphone, #71): a speaker and the
# default output's level; changes made elsewhere (pactl) shown at once; the
# wheel over it changes the volume, middle click mutes; a right click shows
# the volume menu (the volume as a number, mute, the microphone, Output,
# Input, Applications: a program's own volume and output); a left click the
# slider; Show percentage.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
LOG=/tmp/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/pulse.sh
CFG=/tmp/fbwl-volumetooltest
rm -rf $CFG; mkdir -p $CFG
tb() { $H remote _toolbar | tr '\t' '\n' | sed -n "s/^$1=//p"; }
level() { pa_level speakers; }
pa_start $CFG/pa
pactl set-sink-volume speakers 45%
pactl set-sink-volume headphones 30%
printf 'session.screen0.toolbar.tools: workspacename, iconbar, volume, clock\n' > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1; sleep 1
check "the tool: the level" "$(tb volume)" "45%"
check "and a speaker for it" "$(tb volumeicon)" audio-volume-medium-symbolic
# changes made elsewhere: the server's events
pactl set-sink-volume speakers 80%; sleep 0.4
check "a change made elsewhere: shown (the server's event)" "$(tb volume) $(tb volumeicon)" "80% audio-volume-high-symbolic"
pactl set-sink-mute speakers 1; sleep 0.4
check "muted elsewhere: the muted speaker" "$(tb volumeicon)" audio-volume-muted-symbolic
pactl set-sink-mute speakers 0; sleep 0.4
pactl set-default-sink headphones; sleep 0.4
check "another default output: its level" "$(tb volume)" "30%"
pactl set-default-sink speakers; sleep 0.4
check "and back" "$(tb volume) $(tb volumeicon)" "80% audio-volume-high-symbolic"
# the wheel over the tool, middle click
G=$(tb geom); TX=${G%%,*}; R=${G#*,}; TY=${R%%,*}
V=$(tb volumetool); VX=${V%,*}; VW=${V#*,}
MX=$((TX + VX + VW / 2)); MY=$((TY + 8))
I move $MX $MY \; scroll -1; sleep 0.6
check "the wheel up over it: +5%" "$(level) $(tb volume)" "85 85%"
I scroll 1; sleep 0.6
check "down: -5%" "$(level)" 80
I click 2; sleep 0.6
check "middle click: mute" "$(pa_muted speakers) $(tb volumeicon)" "yes audio-volume-muted-symbolic"
I click 2; sleep 0.6
# a right click: the volume menu, its number sets the volume
I click 3; sleep 0.5
check "a right click: the volume menu" "$($H remote _menu)" open
check "with the volume as a number" "$($H remote '_menuitem Volume: 80' | grep -c none)" 0
I move $($H remote '_menuitem Volume') \; scroll -2; sleep 0.8
check "the wheel over the number: +10%" "$(level) $(tb volume)" "90 90%"
I move $($H remote '_menuitem Mute microphone') click 1; sleep 0.6
check "Mute microphone" "$(pa_source_muted mic)" yes
# like pasystray: the outputs, inputs and programs playing
pacat -d speakers --raw --property=application.name=Firefox --property=media.name="A video" < /dev/zero &
PC=$!; sleep 0.6
SI=$(LC_ALL=C pactl list short sink-inputs | awk '{ print $1; exit }')
pactl set-sink-input-volume $SI 50%; sleep 0.3
I key Escape; sleep 0.2
I move $MX $MY click 3; sleep 0.5
check "the outputs, inputs and programs" "$($H remote '_menuitem Output' | grep -c none)$($H remote '_menuitem Input' | grep -c none)$($H remote '_menuitem Applications' | grep -c none)" 000
I move $($H remote '_menuitem Output'); sleep 0.6
check "the outputs" "$($H remote '_menuitem Speakers' | grep -c none)$($H remote '_menuitem Headphones' | grep -c none)" 00
I move $($H remote '_menuitem Headphones') click 1; sleep 0.6
check "an output chosen: the default" "$(LC_ALL=C pactl get-default-sink)" headphones
pactl set-default-sink speakers; sleep 0.3
I move $MX $MY click 3; sleep 0.5
I move $($H remote '_menuitem Input'); sleep 0.6
check "the inputs: no monitor of an output" "$($H remote '_menuitem Microphone' | grep -c none) $($H remote '_menuitem Monitor' | grep -c none)" "0 1"
I move $($H remote '_menuitem Applications'); sleep 0.6
I move $($H remote '_menuitem Firefox'); sleep 0.6
check "a program playing: its own volume" "$($H remote '_menuitem Volume: 50' | grep -c none)" 0
I move $($H remote '_menuitem Volume: 50') \; scroll -1; sleep 0.4
I scroll -1; sleep 0.6
check "the wheel: the program's volume" "$(pa_stream_level $SI) $($H remote '_menuitem Volume: 60' | grep -c none)" "60 0"
I move $($H remote '_menuitem Headphones') click 1; sleep 0.6
check "Play on: moved to another output" "$(pa_stream_sink $SI)" headphones
kill $PC 2>/dev/null; wait $PC 2>/dev/null
I key Escape; sleep 1.6
# a left click: the slider at the tool
vs() { $H remote _volumeslider | tr '\t' '\n' | sed -n "s/^$1=//p"; }
I move $MX $MY click 1; sleep 0.5
check "a left click: the slider, at the level" "$(vs shown) $(vs level)" "1 90"
VG=$(vs geom); VY=${VG#*,}; VY=${VY%%,*}; VH=${VG##*x}
check "above the toolbar at the bottom" "$((VY + VH <= TY))" 1
BAR=$(vs bar); BX=${BAR%%,*}; R=${BAR#*,}; BT=${R%,*}; BB=${R#*,}
I move $BX $(( (BT + BB) / 2 )) \; scroll 1; sleep 0.6
check "the wheel over it: -5%, no OSD over it" "$(level) $(vs level) $($H remote _osd)" "85 85 shown=0"
# a press on the bar sets it there, dragging follows (one pointer: it
# lets go of the button when it ends)
I move $BX $(( (BT + BB) / 2 )) click 1; sleep 0.5
check "a press in the middle of the bar: 50%" "$(level) $(vs level)" "50 50"
Q=$(( BB - (BB - BT) / 4 ))
I down 1 \; wait 200 \; move $BX $Q \; wait 400 \; up 1; sleep 0.5
check "dragged down a quarter: 25%" "$(level) $(vs level)" "25 25"
I down 1 \; wait 200 \; move $BX $(( BT - 40 )) \; wait 400 \; up 1; sleep 0.5
check "dragged above the bar: 100%, still shown" "$(level) $(vs level) $(vs shown)" "100 100 1"
I key Down; sleep 0.5
check "Down: -5%" "$(level)" 95
# dragged with a 1000 Hz mouse: drawn at most once a frame, not at every
# motion (the toolbar's level and the slider)
of() { $H remote _outputs | head -1 | tr '\t' '\n' | sed -n "s/^$1=//p"; }
F1=$(of frames); D1=$(vs draws); T1=$(tb draws)
I fastdrag $BX $(( BB - 4 )) $BX $(( BT + 4 )) 400; sleep 0.4
F2=$(of frames); D2=$(vs draws); T2=$(tb draws)
F=$((F2 - F1)); D=$((D2 - D1)); T=$((T2 - T1))
check "a fast drag: the slider drawn at most once a frame" "$([ $D -ge 2 ] && [ $D -le $((F + 2)) ] && echo ok || echo "$D draws in $F frames")" ok
check "and the toolbar too" "$([ $T -ge 1 ] && [ $T -le $((F + 2)) ] && echo ok || echo "$T draws in $F frames")" ok
I key Down; sleep 0.4
SP=$(vs speaker)
I move ${SP%,*} ${SP#*,} click 1; sleep 0.6
check "the speaker: mutes" "$(pa_muted speakers) $(vs muted)" "yes 1"
I click 1; sleep 0.6
I key Escape; sleep 0.3
check "Escape closes it" "$(vs shown)" 0
I move $MX $MY click 1; sleep 0.4
I click 1; sleep 0.4
check "a click on the tool again closes it" "$(vs shown) $($H remote _menu)" "0 closed"
I click 1; sleep 0.4
I move $BX 20 click 1; sleep 0.4
check "a click elsewhere closes it" "$(vs shown)" 0
# the volume menu's Show percentage: only the speaker, saved; and back
I move $MX $MY click 3; sleep 0.5
I move $($H remote '_menuitem Show percentage') click 1; sleep 0.6
V2=$(tb volumetool); W2=${V2#*,}
check "Show percentage off: only the speaker (narrower), saved" "$([ "$W2" -lt "$VW" ] && echo narrower) $(grep -c 'toolbar.volumePercent:[[:space:]]*false' $CFG/init-wayland)" "narrower 1"
I click 1; sleep 0.6
V3=$(tb volumetool)
check "and on again: the percentage back" "${V3#*,} $(grep -c 'toolbar.volumePercent:[[:space:]]*true' $CFG/init-wayland)" "$VW 1"
I key Escape; sleep 0.3
$H stop
pa_stop
exit $fail
