#!/bin/sh
# volumetool.sh - the toolbar's volume tool (#66): a speaker and the level
# of the default output (here a fake wpctl that keeps a level); it follows
# changes made elsewhere through the change events (a fake pactl subscribe
# fed by this test); the wheel over it changes the volume, middle click
# mutes, a right click shows the volume menu whose number sets it, a left
# click the slider (#66).
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
LOG=/tmp/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
CFG=/tmp/fbwl-volumetooltest
rm -rf $CFG; mkdir -p $CFG/bin
tb() { $H remote _toolbar | tr '\t' '\n' | sed -n "s/^$1=//p"; }
level() { cat $CFG/level; }
cat > $CFG/bin/wpctl <<FAKE
#!/bin/sh
echo "\$*" >> $CFG/calls
case "\$1 \$2" in
"get-volume @DEFAULT_AUDIO_SINK@")
    m=""; [ -f $CFG/muted ] && m=" [MUTED]"
    printf 'Volume: %s%s\n' "\$(awk "BEGIN { printf \"%.2f\", \$(cat $CFG/level) / 100 }")" "\$m" ;;
"get-volume @DEFAULT_AUDIO_SOURCE@")
    m=""; [ -f $CFG/micmuted ] && m=" [MUTED]"; echo "Volume: 1.00\$m" ;;
"set-volume @DEFAULT_AUDIO_SINK@") v=\$3; echo \${v%\%} > $CFG/level ;;
"set-mute @DEFAULT_AUDIO_SINK@") [ -f $CFG/muted ] && rm $CFG/muted || touch $CFG/muted ;;
"set-mute @DEFAULT_AUDIO_SOURCE@") [ -f $CFG/micmuted ] && rm $CFG/micmuted || touch $CFG/micmuted ;;
esac
FAKE
# pactl: subscribe gives the events this test writes; the devices and
# programs playing as pactl --format=json prints them; changes are noted
mkfifo $CFG/events
echo speakers > $CFG/sink
echo 50 > $CFG/streamvol
cat > $CFG/bin/pactl <<FAKE
#!/bin/sh
[ "\$1" = subscribe ] && exec cat $CFG/events
echo "\$*" >> $CFG/pcalls
case "\$1 \$2 \$3" in
"--format=json info ") printf '{"default_sink_name":"%s","default_source_name":"cam"}\\n' "\$(cat $CFG/sink)" ;;
"--format=json list sinks") echo '[{"index":1,"name":"speakers","description":"Speakers","mute":false,"volume":{"mono":{"value":45000}}},{"index":2,"name":"headphones","description":"Headphones","mute":false,"volume":{"mono":{"value":30000}}}]' ;;
"--format=json list sources") echo '[{"index":3,"name":"cam","description":"Webcam","monitor_source":""},{"index":4,"name":"speakers.monitor","description":"Monitor of Speakers","monitor_source":"speakers"}]' ;;
"--format=json list sink-inputs") printf '[{"index":77,"sink":1,"mute":false,"volume":{"front-left":{"value":%d}},"properties":{"application.name":"Firefox","media.name":"A video"}}]\\n' \$(( \$(cat $CFG/streamvol) * 65536 / 100 )) ;;
"set-default-sink "*) echo "\$2" > $CFG/sink ;;
"set-sink-input-volume 77 "*) v=\$3; echo \${v%\%} > $CFG/streamvol ;;
esac
FAKE
chmod +x $CFG/bin/wpctl $CFG/bin/pactl
echo 45 > $CFG/level
printf 'session.screen0.toolbar.tools: workspacename, iconbar, volume, clock\n' > $CFG/init
PATH=$CFG/bin:$PATH FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1; sleep 0.3
exec 3>$CFG/events
sleep 0.8
check "the tool: the level" "$(tb volume)" "45%"
check "and a speaker for it" "$(tb volumeicon)" audio-volume-medium-symbolic
# a change made elsewhere: the event says so
echo 80 > $CFG/level
echo "Event 'change' on sink #56" >&3; sleep 0.6
check "a change made elsewhere: shown (the change event)" "$(tb volume) $(tb volumeicon)" "80% audio-volume-high-symbolic"
touch $CFG/muted
echo "Event 'change' on sink #56" >&3; sleep 0.6
check "muted elsewhere: the muted speaker" "$(tb volumeicon)" audio-volume-muted-symbolic
rm $CFG/muted
echo "Event 'change' on sink-input #90" >&3; sleep 0.6
check "a stream's event is not the level" "$(tb volumeicon)" audio-volume-muted-symbolic
echo "Event 'change' on server" >&3; sleep 0.6
check "the server's (another default): read again" "$(tb volumeicon)" audio-volume-high-symbolic
# the wheel over the tool, middle click
G=$(tb geom); TX=${G%%,*}; R=${G#*,}; TY=${R%%,*}
V=$(tb volumetool); VX=${V%,*}; VW=${V#*,}
MX=$((TX + VX + VW / 2)); MY=$((TY + 8))
I move $MX $MY \; scroll -1; sleep 0.6
check "the wheel up over it: +5%" "$(level) $(tb volume)" "85 85%"
I scroll 1; sleep 0.6
check "down: -5%" "$(level)" 80
I click 2; sleep 0.6
check "middle click: mute" "$(test -f $CFG/muted && echo muted) $(tb volumeicon)" "muted audio-volume-muted-symbolic"
I click 2; sleep 0.6
# a right click: the volume menu, its number sets the volume
I click 3; sleep 0.5
check "a right click: the volume menu" "$($H remote _menu)" open
check "with the volume as a number" "$($H remote '_menuitem Volume: 80' | grep -c none)" 0
I move $($H remote '_menuitem Volume') \; scroll -2; sleep 0.8
check "the wheel over the number: +10%" "$(level) $(tb volume)" "90 90%"
I move $($H remote '_menuitem Mute microphone') click 1; sleep 0.6
check "Mute microphone" "$(test -f $CFG/micmuted && echo muted)" muted
# like pasystray: the outputs, inputs and programs playing
pc() { grep -c -x -- "$1" $CFG/pcalls; }
check "the outputs, inputs and programs" "$($H remote '_menuitem Output' | grep -c none)$($H remote '_menuitem Input' | grep -c none)$($H remote '_menuitem Applications' | grep -c none)" 000
I move $($H remote '_menuitem Output'); sleep 0.6
check "the outputs: no monitor among the inputs, the default ticked" "$($H remote '_menuitem Headphones' | grep -c none)" 0
I move $($H remote '_menuitem Headphones') click 1; sleep 0.6
check "an output chosen: the default" "$(pc 'set-default-sink headphones') $(cat $CFG/sink)" "1 headphones"
I move $MX $MY click 3; sleep 0.5
I move $($H remote '_menuitem Input'); sleep 0.6
check "the inputs: no monitor of an output" "$($H remote '_menuitem Webcam' | grep -c none) $($H remote '_menuitem Monitor' | grep -c none)" "0 1"
I move $($H remote '_menuitem Applications'); sleep 0.6
I move $($H remote '_menuitem Firefox'); sleep 0.6
check "a program playing: its own volume" "$($H remote '_menuitem Volume: 50' | grep -c none)" 0
I move $($H remote '_menuitem Volume: 50') \; scroll -1; sleep 0.6
I scroll -1; sleep 0.6
check "the wheel: the program's volume, in order" "$(pc 'set-sink-input-volume 77 55%')$(pc 'set-sink-input-volume 77 60%') $($H remote '_menuitem Volume: 60' | grep -c none)" "11 0"
I move $($H remote '_menuitem Headphones') click 1; sleep 0.6
check "Play on: moved to another output" "$(pc 'move-sink-input 77 headphones')" 1
I key Escape; sleep 0.3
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
SP=$(vs speaker)
I move ${SP%,*} ${SP#*,} click 1; sleep 0.6
check "the speaker: mutes" "$(test -f $CFG/muted && echo muted) $(vs muted)" "muted 1"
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
exec 3>&-
$H stop
exit $fail
