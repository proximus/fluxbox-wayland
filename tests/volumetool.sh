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
CFG=$FBWL_RUN/fbwl-volumetooltest
rm -rf $CFG; mkdir -p $CFG
tb() { $H remote _toolbar | tr '\t' '\n' | sed -n "s/^$1=//p"; }
level() { pa_level speakers; }
menu() { $H remote _menu; }
# 0 when the open menus have an item whose label starts with $1
no_item() { $H remote "_menuitem $1" | grep -c none; }
# gap: longer than session.doubleClickInterval (250 ms) after a click of
# the same button, so the next press is not taken for a double click
gap() { sleep 0.3; }
pa_start $CFG/pa
pactl set-sink-volume speakers 45%
pactl set-sink-volume headphones 30%
printf 'session.screen0.toolbar.tools: workspacename, iconbar, volume, clock\n' > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1
check "the tool: the level" "$(wait_for 45% tb volume)" "45%"
check "and a speaker for it" "$(tb volumeicon)" audio-volume-medium-symbolic
# changes made elsewhere: the server's events
level_icon() { echo "$(tb volume) $(tb volumeicon)"; }
pactl set-sink-volume speakers 80%
check "a change made elsewhere: shown (the server's event)" "$(wait_for "80% audio-volume-high-symbolic" level_icon)" "80% audio-volume-high-symbolic"
pactl set-sink-mute speakers 1
check "muted elsewhere: the muted speaker" "$(wait_for audio-volume-muted-symbolic tb volumeicon)" audio-volume-muted-symbolic
pactl set-sink-mute speakers 0; wait_for audio-volume-high-symbolic tb volumeicon >/dev/null
pactl set-default-sink headphones
check "another default output: its level" "$(wait_for 30% tb volume)" "30%"
pactl set-default-sink speakers
check "and back" "$(wait_for "80% audio-volume-high-symbolic" level_icon)" "80% audio-volume-high-symbolic"
# the wheel over the tool, middle click
G=$(tb geom); TX=${G%%,*}; R=${G#*,}; TY=${R%%,*}
V=$(tb volumetool); VX=${V%,*}; VW=${V#*,}
MX=$((TX + VX + VW / 2)); MY=$((TY + 8))
level_tb() { echo "$(level) $(tb volume)"; }
I move $MX $MY \; scroll -1
check "the wheel up over it: +5%" "$(wait_for "85 85%" level_tb)" "85 85%"
I scroll 1
check "down: -5%" "$(wait_for 80 level)" 80
muted_icon() { echo "$(pa_muted speakers) $(tb volumeicon)"; }
I click 2
check "middle click: mute" "$(wait_for "yes audio-volume-muted-symbolic" muted_icon)" "yes audio-volume-muted-symbolic"
gap; I click 2; wait_for no pa_muted speakers >/dev/null
# a right click: the volume menu, its number sets the volume
I click 3
check "a right click: the volume menu" "$(wait_for open menu)" open
check "with the volume as a number" "$(no_item 'Volume: 80')" 0
I move $($H remote '_menuitem Volume') \; scroll -2
check "the wheel over the number: +10%" "$(wait_for "90 90%" level_tb)" "90 90%"
I move $($H remote '_menuitem Mute microphone') click 1
check "Mute microphone" "$(wait_for yes pa_source_muted mic)" yes
# like pasystray: the outputs, inputs and programs playing
streams() { LC_ALL=C pactl list short sink-inputs | wc -l; }
pacat -d speakers --raw --property=application.name=Firefox --property=media.name="A video" < /dev/zero &
PC=$!
wait_for 1 streams >/dev/null
SI=$(LC_ALL=C pactl list short sink-inputs | awk '{ print $1; exit }')
pactl set-sink-input-volume $SI 50%; wait_for 50 pa_stream_level $SI >/dev/null
I key Escape; wait_for closed menu >/dev/null
I move $MX $MY click 3; wait_for open menu >/dev/null
three_menus() { echo "$(no_item Output)$(no_item Input)$(no_item Applications)"; }
check "the outputs, inputs and programs" "$(wait_for 000 three_menus)" 000
# a submenu opens after the hover delay: its items show that it is open
outputs() { echo "$(no_item Speakers)$(no_item Headphones)"; }
I move $($H remote '_menuitem Output')
check "the outputs" "$(wait_for 00 outputs)" 00
default_sink() { LC_ALL=C pactl get-default-sink; }
I move $($H remote '_menuitem Headphones') click 1
check "an output chosen: the default" "$(wait_for headphones default_sink)" headphones
pactl set-default-sink speakers; wait_for 90% tb volume >/dev/null
gap; I move $MX $MY click 3; wait_for open menu >/dev/null
inputs() { echo "$(no_item Microphone) $(no_item Monitor)"; }
I move $($H remote '_menuitem Input')
check "the inputs: no monitor of an output" "$(wait_for "0 1" inputs)" "0 1"
I move $($H remote '_menuitem Applications'); wait_for 0 no_item Firefox >/dev/null
I move $($H remote '_menuitem Firefox')
check "a program playing: its own volume" "$(wait_for 0 no_item 'Volume: 50')" 0
stream_and_item() { echo "$(pa_stream_level $SI) $(no_item 'Volume: 60')"; }
I move $($H remote '_menuitem Volume: 50') \; scroll -1
I scroll -1
check "the wheel: the program's volume" "$(wait_for "60 0" stream_and_item)" "60 0"
I move $($H remote '_menuitem Headphones') click 1
check "Play on: moved to another output" "$(wait_for headphones pa_stream_sink $SI)" headphones
kill $PC 2>/dev/null; wait $PC 2>/dev/null
I key Escape; wait_for closed menu >/dev/null
# the level shown by the wheel over the tool is gone (the slider's check
# below: no level over it)
wait_for shown=0 $H remote _osd >/dev/null
# a left click: the slider at the tool
vs() { $H remote _volumeslider | tr '\t' '\n' | sed -n "s/^$1=//p"; }
shown_level() { echo "$(vs shown) $(vs level)"; }
gap; I move $MX $MY click 1
check "a left click: the slider, at the level" "$(wait_for "1 90" shown_level)" "1 90"
VG=$(vs geom); VY=${VG#*,}; VY=${VY%%,*}; VH=${VG##*x}
check "above the toolbar at the bottom" "$((VY + VH <= TY))" 1
BAR=$(vs bar); BX=${BAR%%,*}; R=${BAR#*,}; BT=${R%,*}; BB=${R#*,}
levels_osd() { echo "$(level) $(vs level) $($H remote _osd)"; }
levels() { echo "$(level) $(vs level)"; }
I move $BX $(( (BT + BB) / 2 )) \; scroll 1
check "the wheel over it: -5%, no OSD over it" "$(wait_for "85 85 shown=0" levels_osd)" "85 85 shown=0"
# a press on the bar sets it there, dragging follows (one pointer: it
# lets go of the button when it ends)
gap; I move $BX $(( (BT + BB) / 2 )) click 1
check "a press in the middle of the bar: 50%" "$(wait_for "50 50" levels)" "50 50"
Q=$(( BB - (BB - BT) / 4 ))
gap; I down 1 \; wait 200 \; move $BX $Q \; wait 400 \; up 1
check "dragged down a quarter: 25%" "$(wait_for "25 25" levels)" "25 25"
levels_shown() { echo "$(level) $(vs level) $(vs shown)"; }
gap; I down 1 \; wait 200 \; move $BX $(( BT - 40 )) \; wait 400 \; up 1
check "dragged above the bar: 100%, still shown" "$(wait_for "100 100 1" levels_shown)" "100 100 1"
I key Down
check "Down: -5%" "$(wait_for 95 level)" 95
# dragged with a 1000 Hz mouse: drawn at most once a frame, not at every
# motion (the toolbar's level and the slider)
of() { $H remote _outputs | head -1 | tr '\t' '\n' | sed -n "s/^$1=//p"; }
F1=$(of frames); D1=$(vs draws); T1=$(tb draws)
gap; I fastdrag $BX $(( BB - 4 )) $BX $(( BT + 4 )) 400
F2=$(of frames); D2=$(vs draws); T2=$(tb draws)
F=$((F2 - F1)); D=$((D2 - D1)); T=$((T2 - T1))
check "a fast drag: the slider drawn at most once a frame" "$([ $D -ge 2 ] && [ $D -le $((F + 2)) ] && echo ok || echo "$D draws in $F frames")" ok
check "and the toolbar too" "$([ $T -ge 1 ] && [ $T -le $((F + 2)) ] && echo ok || echo "$T draws in $F frames")" ok
I key Down
SP=$(vs speaker)
muted_both() { echo "$(pa_muted speakers) $(vs muted)"; }
gap; I move ${SP%,*} ${SP#*,} click 1
check "the speaker: mutes" "$(wait_for "yes 1" muted_both)" "yes 1"
gap; I click 1; wait_for no pa_muted speakers >/dev/null
I key Escape
check "Escape closes it" "$(wait_for 0 vs shown)" 0
shown_menu() { echo "$(vs shown) $(menu)"; }
gap; I move $MX $MY click 1; wait_for 1 vs shown >/dev/null
gap; I click 1
check "a click on the tool again closes it" "$(wait_for "0 closed" shown_menu)" "0 closed"
gap; I click 1; wait_for 1 vs shown >/dev/null
gap; I move $BX 20 click 1
check "a click elsewhere closes it" "$(wait_for 0 vs shown)" 0
# the volume menu's Show percentage: only the speaker, saved; and back
percent_off() { V2=$(tb volumetool); W2=${V2#*,}; echo "$([ "$W2" -lt "$VW" ] && echo narrower) $(grep -c 'toolbar.volumePercent:[[:space:]]*false' $CFG/init-wayland)"; }
percent_on() { V3=$(tb volumetool); echo "${V3#*,} $(grep -c 'toolbar.volumePercent:[[:space:]]*true' $CFG/init-wayland)"; }
I move $MX $MY click 3; wait_for open menu >/dev/null
gap; I move $($H remote '_menuitem Show percentage') click 1
check "Show percentage off: only the speaker (narrower), saved" "$(wait_for "narrower 1" percent_off)" "narrower 1"
gap; I click 1
check "and on again: the percentage back" "$(wait_for "$VW 1" percent_on)" "$VW 1"
I key Escape
$H stop
pa_stop
exit $fail
