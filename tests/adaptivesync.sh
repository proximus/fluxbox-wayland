#!/bin/sh
# adaptivesync.sh - adaptive sync (VRR) per monitor (#18):
# session.screen0.output.<name>.adaptiveSync false, true or fullscreen (the
# default). What a monitor should do (_outputs: vrrwant, adaptive sync on;
# vrrsteady, a frame at every refresh) follows its setting and its
# windows: with fullscreen adaptive sync stays on and the desktop is held
# at the highest rate while no fullscreen window is shown.
# Configuration > Display > Adaptive sync writes the setting. The headless
# monitor cannot do adaptive sync (said once in the log; the real switch
# is tested at the desk); FBWL_TEST_OUTPUT_VRR=1 lets it count as on, to
# test the steady frames.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
LOG=/tmp/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
of() { $H remote _outputs | awk -F'\t' -v f="$1" '{ for (i=3;i<=NF;i++) if (index($i,f"=")==1) print substr($i,length(f)+2) }' | head -1; }
plan() { echo "$(of vrrwant) $(of vrrsteady)"; }
setting() { sed -n "s/^session.screen0.output.HEADLESS-1.adaptiveSync:[[:space:]]*//p" $CFG/init-wayland; }
# frames committed in a second, nothing changing on the screen
fps() { a=$(of frames); sleep 1; b=$(of frames); echo $((b - a)); }
CFG=/tmp/fbwl-adaptivesynctest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n  [config] (Configuration)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\n' $CFG > $CFG/init
printf '! test\n' > $CFG/init-wayland
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1; sleep 0.5

check "the default is fullscreen" "$(of vrrmode)" fullscreen
check "the desktop: on, steady" "$(plan)" "1 1"
check "the monitor cannot: said once" "$(grep -c 'HEADLESS-1: no adaptive sync (the monitor or the graphics card cannot)' $LOG)" 1
check "and it has none" "$(of vrr)" 0
check "without adaptive sync the desktop is not held (its rate is fixed)" \
      "$(n=$(fps); [ "$n" -le 5 ] && echo idle || echo "$n frames")" idle
$H run "foot -T vrr"; sleep 1.2
check "a window: on, steady" "$(plan)" "1 1"
$H remote Fullscreen >/dev/null; sleep 0.5
check "a fullscreen window: on, its own rate" "$(plan)" "1 0"
$H remote "Workspace 2" >/dev/null; sleep 0.4
check "the fullscreen window on another workspace: steady" "$(plan)" "1 1"
$H remote "Workspace 1" >/dev/null; sleep 0.4
check "back to it: its own rate" "$(plan)" "1 0"
$H remote Fullscreen >/dev/null; sleep 0.4
check "fullscreen ended: steady" "$(plan)" "1 1"
check "no failed commits" "$(grep -c 'adaptive sync could not be switched' $LOG)" 0

# the setting, Reconfigure: applied
printf '! test\nsession.screen0.output.HEADLESS-1.adaptiveSync:\ttrue\n' > $CFG/init-wayland
$H remote Reconfigure >/dev/null; sleep 0.5
check "true: on, following what is drawn" "$(of vrrmode) $(plan)" "true 1 0"
printf '! test\nsession.screen0.output.HEADLESS-1.adaptiveSync:\tfalse\n' > $CFG/init-wayland
$H remote Reconfigure >/dev/null; sleep 0.5
check "false: off" "$(of vrrmode) $(plan)" "false 0 0"
printf '! test\nsession.screen0.output.HEADLESS-1.adaptiveSync:\tsometimes\n' > $CFG/init-wayland
$H remote Reconfigure >/dev/null; sleep 0.5
check "an unknown value is reported" "$(grep -c 'HEADLESS-1: adaptiveSync sometimes: false, true or fullscreen' $LOG)" 1
check "and counts as the default" "$(of vrrmode)" fullscreen

# Configuration > Display > Adaptive sync > On (after Off): live, saved
printf '! test\n' > $CFG/init-wayland
$H remote Reconfigure >/dev/null; sleep 0.5
$H remote RootMenu >/dev/null; sleep 0.3
I key c; I key Right; I key d; I key Right; I key a; I key Right; I key Down; I key Return; sleep 0.5
check "the menu: On" "$(of vrrmode) $(plan)" "true 1 0"
check "saved in init-wayland" "$(setting)" true
check "the rest of init-wayland is kept" "$(head -1 $CFG/init-wayland)" "! test"
I key Up; I key Return; sleep 0.5
check "the menu: Off" "$(of vrrmode) $(setting)" "false false"
I key Down; I key Down; I key Return; sleep 0.5
check "the menu: Fullscreen only" "$(of vrrmode) $(setting)" "fullscreen fullscreen"
I key Escape; I key Escape; I key Escape; sleep 0.3
$H remote Reconfigure >/dev/null; sleep 0.5
check "Reconfigure keeps it" "$(of vrrmode)" fullscreen
$H stop

# the steady desktop, with adaptive sync counted as on
printf '! test\n' > $CFG/init-wayland
FBWL_TEST_OUTPUT_VRR=1 FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1; sleep 0.5
$H run "foot -T vrr"; sleep 1.2
check "an idle desktop gets a frame at every refresh" \
      "$(n=$(fps); [ "$n" -ge 40 ] && echo steady || echo "$n frames")" steady
a=$(of frames); r=$(of repeats); sleep 1; b=$(of frames); s=$(of repeats)
check "and they are the shown frame again, not rendered (no GPU work)" \
      "$([ $((s - r)) -ge $((b - a - 3)) ] && [ $((b - a)) -ge 40 ] && echo repeated || echo "$((s - r)) of $((b - a))")" repeated
# the refreshes are counted (#70): how evenly they come, late ones apart
p1=$(of presents); sleep 1; p2=$(of presents)
check "each refresh counted, the late ones as rendered/repeats" \
      "$([ $((p2 - p1)) -ge 40 ] && echo counted || echo "$((p2 - p1)) presents") $(of late | grep -c '^[0-9]*/[0-9]*$')" "counted 1"
$H remote Fullscreen >/dev/null; sleep 0.5
check "an idle fullscreen window: its own rate (no frames of ours)" \
      "$(n=$(fps); [ "$n" -le 5 ] && echo own || echo "$n frames")" own
$H remote Fullscreen >/dev/null; sleep 0.5
check "fullscreen ended: steady again" "$(n=$(fps); [ "$n" -ge 40 ] && echo steady || echo "$n frames")" steady
printf '! test\nsession.screen0.output.HEADLESS-1.adaptiveSync:\ttrue\n' > $CFG/init-wayland
$H remote Reconfigure >/dev/null; sleep 0.5
check "true: the idle desktop gets no frames" "$(n=$(fps); [ "$n" -le 5 ] && echo idle || echo "$n frames")" idle
$H stop
exit $fail
