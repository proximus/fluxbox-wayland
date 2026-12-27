#!/bin/sh
# adaptivesync.sh - adaptive sync (VRR) per monitor (#18):
# session.screen0.output.<name>.adaptiveSync false, true or fullscreen (the
# default: only while a fullscreen window is shown on it). What the
# monitor should have (vrrwant in _outputs) follows its setting and its
# windows; Configuration > Display > Adaptive sync writes the setting. The
# headless monitor cannot do adaptive sync: it is said once in the log and
# its frames go on (the real switch is tested at the desk).
cd "$(dirname "$0")/.."
H=scripts/headless.sh
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
LOG=/tmp/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
of() { $H remote _outputs | awk -F'\t' -v f="$1" '{ for (i=3;i<=NF;i++) if (index($i,f"=")==1) print substr($i,length(f)+2) }' | head -1; }
setting() { sed -n "s/^session.screen0.output.HEADLESS-1.adaptiveSync:[[:space:]]*//p" $CFG/init-wayland; }
frames() { $H remote _windows | awk -F'\t' '/title=vrr/ {print $1}' | head -1; }
CFG=/tmp/fbwl-adaptivesynctest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n  [config] (Configuration)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\n' $CFG > $CFG/init
printf '! test\n' > $CFG/init-wayland
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1; sleep 0.5

check "the default is fullscreen" "$(of vrrmode)" fullscreen
check "no fullscreen window: not wanted" "$(of vrrwant)" 0
$H run "foot -T vrr"; sleep 1.2
check "a window: not wanted" "$(of vrrwant)" 0
$H remote Fullscreen >/dev/null; sleep 0.5
check "a fullscreen window: wanted" "$(of vrrwant)" 1
check "the monitor cannot: said once" "$(grep -c 'HEADLESS-1: no adaptive sync (the monitor or the graphics card cannot)' $LOG)" 1
check "and it has none" "$(of vrr)" 0
$H remote "Workspace 2" >/dev/null; sleep 0.4
check "the fullscreen window on another workspace: not wanted" "$(of vrrwant)" 0
$H remote "Workspace 1" >/dev/null; sleep 0.4
check "back to it: wanted" "$(of vrrwant)" 1
$H remote Fullscreen >/dev/null; sleep 0.4
check "fullscreen ended: not wanted" "$(of vrrwant)" 0
check "the monitor still draws (no failed commits)" "$(grep -c 'adaptive sync could not be switched' $LOG)" 0

# the setting, Reconfigure: applied
printf '! test\nsession.screen0.output.HEADLESS-1.adaptiveSync:\ttrue\n' > $CFG/init-wayland
$H remote Reconfigure >/dev/null; sleep 0.5
check "true: wanted on the desktop too" "$(of vrrmode) $(of vrrwant)" "true 1"
printf '! test\nsession.screen0.output.HEADLESS-1.adaptiveSync:\tfalse\n' > $CFG/init-wayland
$H remote Reconfigure >/dev/null; sleep 0.5
$H remote Fullscreen >/dev/null; sleep 0.4
check "false: not even fullscreen" "$(of vrrmode) $(of vrrwant)" "false 0"
$H remote Fullscreen >/dev/null; sleep 0.4
printf '! test\nsession.screen0.output.HEADLESS-1.adaptiveSync:\tsometimes\n' > $CFG/init-wayland
$H remote Reconfigure >/dev/null; sleep 0.5
check "an unknown value is reported" "$(grep -c 'HEADLESS-1: adaptiveSync sometimes: false, true or fullscreen' $LOG)" 1
check "and counts as the default" "$(of vrrmode)" fullscreen

# Configuration > Display > Adaptive sync > On (after Off): live, saved
printf '! test\n' > $CFG/init-wayland
$H remote Reconfigure >/dev/null; sleep 0.5
$H remote RootMenu >/dev/null; sleep 0.3
I key c; I key Right; I key d; I key Right; I key a; I key Right; I key Down; I key Return; sleep 0.5
check "the menu: On" "$(of vrrmode) $(of vrrwant)" "true 1"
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
exit $fail
