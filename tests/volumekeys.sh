#!/bin/sh
# volumekeys.sh - the volume keys out of the box (#61): without lines in
# the keys file, XF86AudioRaiseVolume / LowerVolume / Mute / MicMute run
# SetVolume +5% / -5%, ToggleMute, ToggleMicMute through wpctl (here a
# fake one in PATH that keeps a level), kept within 0..100 %, and show the
# level (_osd). Held, the volume keys repeat; a binding in the keys file
# wins; session.keyDefaults: false leaves the keys alone; without wpctl and
# pactl it is said once.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
LOG=/tmp/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
CFG=/tmp/fbwl-volumekeystest
rm -rf $CFG; mkdir -p $CFG/bin
level() { cat $CFG/level; }
osd() { $H remote _osd | tr '\t' '\n' | sed -n "s/^$1=//p"; }
calls() { grep -c "$1" $CFG/calls 2>/dev/null || echo 0; }
# a wpctl that keeps a level and a mute
cat > $CFG/bin/wpctl <<FAKE
#!/bin/sh
echo "\$*" >> $CFG/calls
case "\$1" in
get-volume)
    m=""; [ -f $CFG/muted ] && m=" [MUTED]"
    printf 'Volume: %s%s\n' "\$(awk "BEGIN { printf \"%.2f\", \$(cat $CFG/level) / 100 }")" "\$m" ;;
set-volume) v=\$3; echo \${v%\%} > $CFG/level ;;
set-mute) [ "\$2" = @DEFAULT_AUDIO_SINK@ ] && { [ -f $CFG/muted ] && rm $CFG/muted || touch $CFG/muted; } ;;
esac
FAKE
chmod +x $CFG/bin/wpctl
echo 45 > $CFG/level
printf 'Mod1 F2 :Exec true\n' > $CFG/keys
printf 'session.keyFile: %s/keys\n' $CFG > $CFG/init
PATH=$CFG/bin:$PATH FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1; sleep 0.5

I key XF86AudioRaiseVolume; sleep 0.5
check "the raise volume key, unbound: +5%" "$(level)" 50
check "through wpctl's default output" "$(calls 'set-volume @DEFAULT_AUDIO_SINK@ 50%')" 1
check "the level on screen" "$(osd shown) $(osd label) $(osd level)" "1 Volume 50% 50"
I key XF86AudioLowerVolume; sleep 0.5
check "the lower volume key: -5%" "$(level)" 45
I key XF86AudioMute; sleep 0.5
check "mute" "$(test -f $CFG/muted && echo muted) $(osd muted)" "muted 1"
I key XF86AudioMute; sleep 0.5
check "and back" "$(test -f $CFG/muted && echo muted || echo on) $(osd muted)" "on 0"
I key XF86AudioMicMute; sleep 0.5
check "the microphone's mute" "$(calls 'set-mute @DEFAULT_AUDIO_SOURCE@ toggle')" 1
echo 98 > $CFG/level
I key XF86AudioRaiseVolume; sleep 0.5
check "not above 100%" "$(level)" 100
sleep 2
check "the level is gone after a moment" "$(osd shown)" 0

# held: repeated (after the repeat delay), the changes added up
echo 10 > $CFG/level
I keydown XF86AudioRaiseVolume \; wait 1600 \; keyup XF86AudioRaiseVolume; sleep 0.8
check "held, the key repeats" "$(n=$(level); [ "$n" -ge 30 ] && echo repeats || echo "level $n")" repeats
n=$(level); sleep 0.5
check "released, it stops" "$(level)" "$n"

# a binding in the keys file wins
printf 'XF86AudioRaiseVolume :Exec touch %s/own\n' $CFG > $CFG/keys
$H remote Reconfigure >/dev/null; sleep 0.5
echo 45 > $CFG/level
I key XF86AudioRaiseVolume; sleep 0.5
check "the keys file's binding wins" "$(test -f $CFG/own && echo own) $(level)" "own 45"
# the defaults off
printf 'Mod1 F2 :Exec true\n' > $CFG/keys
printf 'session.keyFile: %s/keys\nsession.keyDefaults: false\n' $CFG > $CFG/init
$H remote Reconfigure >/dev/null; sleep 0.5
I key XF86AudioRaiseVolume; sleep 0.5
check "session.keyDefaults false: the key does nothing" "$(level)" 45
$H stop

# neither wpctl nor pactl (where the system has none): said once
if command -v wpctl >/dev/null 2>&1 || command -v pactl >/dev/null 2>&1; then
    echo "skip no volume program: this system has wpctl or pactl"
else
    printf 'session.keyFile: %s/keys\n' $CFG > $CFG/init
    FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1; sleep 0.5
    I key XF86AudioRaiseVolume; I key XF86AudioMute; sleep 0.5
    check "no volume program: said once" "$(grep -c 'volume: neither wpctl (PipeWire) nor pactl (PulseAudio) is installed' $LOG)" 1
    $H stop
fi
exit $fail
