#!/bin/sh
# tearing.sh - tearing page flips (tearing-control-v1, #44): a window that
# asks for async presentation (vsync off) gets them when
# session.screen0.allowTearing is on (init-wayland, Configuration > Display
# > Allow tearing), it is fullscreen on the monitor and it has the focus;
# not otherwise. The headless monitor takes them (it ignores the flag), so
# _outputs tearing= says what was asked for.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
LOG=/tmp/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
of() { $H remote _outputs | awk -F'\t' -v f="$1" '{ for (i=3;i<=NF;i++) if (index($i,f"=")==1) print substr($i,length(f)+2) }' | head -1; }
hint() { $H remote _windows | awk -F'\t' -v t="title=$1" '{ok=0; v=""; for (i=1;i<=NF;i++) { if ($i==t) ok=1; if (index($i,"tearing=")==1) v=substr($i,9) } if (ok) print v}'; }
tears() { sleep 0.3; of tearing; }
CFG=/tmp/fbwl-tearingtest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n  [config] (Configuration)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\n' $CFG > $CFG/init
printf '! test\n' > $CFG/init-wayland
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1; sleep 0.5
. /tmp/fbwl-headless.env
$H run "foot -T other"; sleep 1.2
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/tearing-client async game & P=$!
sleep 1
check "the game's hint" "$(hint game)" async
check "the terminal's" "$(hint other)" vsync
check "not allowed (the default), in a window: no tearing" "$(tears)" 0
$H remote Fullscreen >/dev/null
check "not allowed, fullscreen: no tearing" "$(tears)" 0

printf '! test\nsession.screen0.allowTearing:\ttrue\n' > $CFG/init-wayland
$H remote Reconfigure >/dev/null; sleep 0.5
check "allowed, fullscreen and focused: tearing page flips" "$(tears)" 1
a=$(of frames); sleep 0.5; b=$(of frames)
check "its frames go on" "$([ $((b - a)) -ge 10 ] && echo yes || echo "$((b - a)) frames")" yes
$H remote NextWindow >/dev/null
check "the focus on another window: none" "$(tears)" 0
$H remote NextWindow >/dev/null
check "focused again: tearing" "$(tears)" 1
$H remote Fullscreen >/dev/null
check "fullscreen ended: none" "$(tears)" 0
kill $P 2>/dev/null; sleep 0.3

WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/tearing-client vsync vsyncgame & P=$!
sleep 1
$H remote Fullscreen >/dev/null
check "a fullscreen window asking for vsync: none" "$(hint vsyncgame) $(tears)" "vsync 0"
$H remote Fullscreen >/dev/null
kill $P 2>/dev/null
check "no refused tearing flips here" "$(grep -c 'tearing page flips refused' $LOG)" 0

# Configuration > Display > Allow tearing: off again, saved
$H remote RootMenu >/dev/null; sleep 0.3
I key c; I key Right; I key d; I key Right; sleep 0.3
I move $($H remote '_menuitem Allow tearing') click 1; sleep 0.5
check "the menu switched it off, in init-wayland" "$(sed -n 's/^session.screen0.allowTearing:[[:space:]]*//p' $CFG/init-wayland)" false
I key Escape; I key Escape; I key Escape
$H stop
exit $fail
