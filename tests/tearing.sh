#!/bin/sh
# tearing.sh - tearing page flips (tearing-control-v1, #44): a window that
# asks for async presentation (vsync off) gets them when
# session.screen0.allowTearing is on (init-wayland, Configuration > Display
# > Allow tearing), it is fullscreen on the monitor and it has the focus;
# not otherwise. The headless monitor takes them (it ignores the flag), so
# _outputs tearing= says what was asked for.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
LOG=$FBWL_RUN/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
of() { $H remote _outputs | awk -F'\t' -v f="$1" '{ for (i=3;i<=NF;i++) if (index($i,f"=")==1) print substr($i,length(f)+2) }' | head -1; }
hint() { $H remote _windows | awk -F'\t' -v t="title=$1" '{ok=0; v=""; for (i=1;i<=NF;i++) { if ($i==t) ok=1; if (index($i,"tearing=")==1) v=substr($i,9) } if (ok) print v}'; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
# whether the last frames asked for tearing page flips: none (0) is checked
# after some frames (tears); a change is waited for (tearing)
tears() { sleep 0.3; of tearing; }
tearing() { wait_for "$1" of tearing; }
focused() { $H remote _windows | awk -F'\t' '$3=="focused=1" { for (i=1;i<=NF;i++) if (index($i,"title=")==1) print substr($i,7) }'; }
titled() { $H remote _windows | awk -F'\t' -v t="title=$1" '{ for (i=1;i<=NF;i++) if ($i==t) c++ } END { print c+0 }'; }
CFG=$FBWL_RUN/fbwl-tearingtest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n  [config] (Configuration)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\n' $CFG > $CFG/init
printf '! test\n' > $CFG/init-wayland
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1
. $FBWL_RUN/fbwl-headless.env
$H run "foot -T other"; wait_for other focused >/dev/null
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/tearing-client async game & P=$!
wait_for game focused >/dev/null
check "the game's hint" "$(wait_for async hint game)" async
check "the terminal's" "$(hint other)" vsync
check "not allowed (the default), in a window: no tearing" "$(tears)" 0
$H remote Fullscreen >/dev/null
check "not allowed, fullscreen: no tearing" "$(tears)" 0

printf '! test\nsession.screen0.allowTearing:\ttrue\n' > $CFG/init-wayland
reconfigure
check "allowed, fullscreen and focused: tearing page flips" "$(tearing 1)" 1
a=$(of frames); sleep 0.5; b=$(of frames)
check "its frames go on" "$([ $((b - a)) -ge 10 ] && echo yes || echo "$((b - a)) frames")" yes
$H remote NextWindow >/dev/null
check "the focus on another window: none" "$(tearing 0)" 0
$H remote NextWindow >/dev/null
check "focused again: tearing" "$(tearing 1)" 1
$H remote Fullscreen >/dev/null
check "fullscreen ended: none" "$(tearing 0)" 0
kill $P 2>/dev/null; wait_for 0 titled game >/dev/null

WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/tearing-client vsync vsyncgame & P=$!
wait_for vsyncgame focused >/dev/null
$H remote Fullscreen >/dev/null
check "a fullscreen window asking for vsync: none" "$(hint vsyncgame) $(tears)" "vsync 0"
$H remote Fullscreen >/dev/null
kill $P 2>/dev/null
check "no refused tearing flips here" "$(grep -c 'tearing page flips refused' $LOG)" 0

# Configuration > Display > Allow tearing: off again, saved
# the keys and the click are done when fbwl-input returns
$H remote RootMenu >/dev/null; wait_for open $H remote _menu >/dev/null
I key c; I key Right; I key d; I key Right
I move $($H remote '_menuitem Allow tearing') click 1
check "the menu switched it off, in init-wayland" "$(sed -n 's/^session.screen0.allowTearing:[[:space:]]*//p' $CFG/init-wayland)" false
I key Escape; I key Escape; I key Escape
$H stop
exit $fail
