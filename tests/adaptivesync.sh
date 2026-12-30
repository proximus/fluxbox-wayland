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
. tests/lib/wait.sh
. tests/lib/fbwl.sh
of() { $H remote _outputs | awk -F'\t' -v f="$1" '{ for (i=3;i<=NF;i++) if (index($i,f"=")==1) print substr($i,length(f)+2) }' | head -1; }
plan() { echo "$(of vrrwant) $(of vrrsteady)"; }
setting() { sed -n "s/^session.screen0.output.HEADLESS-1.adaptiveSync:[[:space:]]*//p" $CFG/init-wayland; }
# frames committed in a second, nothing changing on the screen (the
# second is the measurement)
fps() { a=$(of frames); sleep 1; b=$(of frames); echo $((b - a)); }
# quiet: no frame within 100 ms (what the step before drew is done)
quiet() { a=$(of frames); sleep 0.1; [ "$(of frames)" = "$a" ] && echo quiet || echo busy; }
CFG=/tmp/fbwl-adaptivesynctest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n  [config] (Configuration)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\n' $CFG > $CFG/init
printf '! test\n' > $CFG/init-wayland
said_cannot() { grep -c 'HEADLESS-1: no adaptive sync (the monitor or the graphics card cannot)' $LOG; }
focused_title() { $H remote _windows | awk -F'\t' '$3=="focused=1" { for (i=1;i<=NF;i++) if (index($i,"title=")==1) print substr($i,7) }'; }
client_size() { $H remote _windows | tr '\t' '\n' | sed -n 's/^client=//p' | head -1; }
OUT_SIZE() { $H remote _outputs | head -1 | cut -f2 | cut -d, -f3; }
menu() { $H remote _menu; }
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1

check "the default is fullscreen" "$(wait_for fullscreen of vrrmode)" fullscreen
check "the desktop: on, steady" "$(wait_for "1 1" plan)" "1 1"
# said at the first frame
check "the monitor cannot: said once" "$(wait_for 1 said_cannot)" 1
check "and it has none" "$(of vrr)" 0
wait_for quiet quiet >/dev/null
check "without adaptive sync the desktop is not held (its rate is fixed)" \
      "$(n=$(fps); [ "$n" -le 5 ] && echo idle || echo "$n frames")" idle
$H run "foot -T vrr"; wait_for vrr focused_title >/dev/null
check "a window: on, steady" "$(wait_for "1 1" plan)" "1 1"
$H remote Fullscreen >/dev/null
check "a fullscreen window: on, its own rate" "$(wait_for "1 0" plan)" "1 0"
$H remote "Workspace 2" >/dev/null
check "the fullscreen window on another workspace: steady" "$(wait_for "1 1" plan)" "1 1"
$H remote "Workspace 1" >/dev/null
check "back to it: its own rate" "$(wait_for "1 0" plan)" "1 0"
$H remote Fullscreen >/dev/null
check "fullscreen ended: steady" "$(wait_for "1 1" plan)" "1 1"
check "no failed commits" "$(grep -c 'adaptive sync could not be switched' $LOG)" 0

# the setting, Reconfigure: applied
mode_plan() { echo "$(of vrrmode) $(plan)"; }
said_unknown() { grep -c 'HEADLESS-1: adaptiveSync sometimes: false, true or fullscreen' $LOG; }
printf '! test\nsession.screen0.output.HEADLESS-1.adaptiveSync:\ttrue\n' > $CFG/init-wayland
reconfigure
check "true: on, following what is drawn" "$(wait_for "true 1 0" mode_plan)" "true 1 0"
printf '! test\nsession.screen0.output.HEADLESS-1.adaptiveSync:\tfalse\n' > $CFG/init-wayland
reconfigure
check "false: off" "$(wait_for "false 0 0" mode_plan)" "false 0 0"
printf '! test\nsession.screen0.output.HEADLESS-1.adaptiveSync:\tsometimes\n' > $CFG/init-wayland
reconfigure
check "an unknown value is reported" "$(wait_for 1 said_unknown)" 1
check "and counts as the default" "$(of vrrmode)" fullscreen

# Configuration > Display > Adaptive sync > On (after Off): live, saved
mode_setting() { echo "$(of vrrmode) $(setting)"; }
printf '! test\n' > $CFG/init-wayland
reconfigure
$H remote RootMenu >/dev/null; wait_for open menu >/dev/null
I key c; I key Right; I key d; I key Right; I key a; I key Right; I key Down; I key Return
check "the menu: On" "$(wait_for "true 1 0" mode_plan)" "true 1 0"
check "saved in init-wayland" "$(wait_for true setting)" true
check "the rest of init-wayland is kept" "$(head -1 $CFG/init-wayland)" "! test"
I key Up; I key Return
check "the menu: Off" "$(wait_for "false false" mode_setting)" "false false"
I key Down; I key Down; I key Return
check "the menu: Fullscreen only" "$(wait_for "fullscreen fullscreen" mode_setting)" "fullscreen fullscreen"
I key Escape; I key Escape; I key Escape; wait_for closed menu >/dev/null
reconfigure
check "Reconfigure keeps it" "$(of vrrmode)" fullscreen
$H stop

# the steady desktop, with adaptive sync counted as on
printf '! test\n' > $CFG/init-wayland
FBWL_TEST_OUTPUT_VRR=1 FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1
wait_for "1 1" plan >/dev/null
$H run "foot -T vrr"; wait_for vrr focused_title >/dev/null
check "an idle desktop gets a frame at every refresh" \
      "$(n=$(fps); [ "$n" -ge 40 ] && echo steady || echo "$n frames")" steady
a=$(of frames); r=$(of repeats); sleep 1; b=$(of frames); s=$(of repeats)
check "and they are the shown frame again, not rendered (no GPU work)" \
      "$([ $((s - r)) -ge $((b - a - 3)) ] && [ $((b - a)) -ge 40 ] && echo repeated || echo "$((s - r)) of $((b - a))")" repeated
# the refreshes are counted (#70): how evenly they come, late ones apart
p1=$(of presents); sleep 1; p2=$(of presents)
check "each refresh counted, the late ones as rendered/repeats" \
      "$([ $((p2 - p1)) -ge 40 ] && echo counted || echo "$((p2 - p1)) presents") $(of late | grep -c '^[0-9]*/[0-9]*$')" "counted 1"
$H remote Fullscreen >/dev/null
# foot drawn at the fullscreen size, then measured idle
wait_for "$(OUT_SIZE)" client_size >/dev/null; wait_for quiet quiet >/dev/null
check "an idle fullscreen window: its own rate (no frames of ours)" \
      "$(n=$(fps); [ "$n" -le 5 ] && echo own || echo "$n frames")" own
$H remote Fullscreen >/dev/null
wait_for "1 1" plan >/dev/null
check "fullscreen ended: steady again" "$(n=$(fps); [ "$n" -ge 40 ] && echo steady || echo "$n frames")" steady
printf '! test\nsession.screen0.output.HEADLESS-1.adaptiveSync:\ttrue\n' > $CFG/init-wayland
reconfigure
wait_for "1 0" plan >/dev/null; wait_for quiet quiet >/dev/null
check "true: the idle desktop gets no frames" "$(n=$(fps); [ "$n" -le 5 ] && echo idle || echo "$n frames")" idle
$H stop
exit $fail
