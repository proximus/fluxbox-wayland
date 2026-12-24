#!/bin/sh
# tabdrag.sh - a tab dragged with StartTabbing (Control+drag on the
# titlebar): the tab follows the pointer and an outline shows where it goes,
# the window under the pointer (attached as a tab there) or, over the
# desktop, where it will be a window of its own (the whole window moved if
# it is its only tab); over its own window nowhere. Over a titlebar's tabs a
# marker shows the spot between them: along its own tabs it moves there,
# into another window it goes in there. Letting go does that.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
wfield() { $H remote _windows | awk -F'\t' -v t="title=$1" -v f="$2" '{ok=0; v=""; for (i=1;i<=NF;i++) { if ($i==t) ok=1; if (index($i,f"=")==1) v=substr($i,length(f)+2) } if (ok) print v}'; }
drag() { $H remote _tabdrag | tr '\t' '\n' | sed -n "s/^$1=//p"; }
gx() { wfield "$1" geom | cut -d, -f1; }
gy() { wfield "$1" geom | cut -d, -f2; }
# Control+drag from the titlebar of $1 (GRAB pixels from its left, default 40) to $2,$3 then $4,$5 (each held 0.8 s), let go there
tabdrag() {
    x=$(( $(gx "$1") + ${GRAB:-40} )); y=$(( $(gy "$1") + 8 ))
    I keydown Control+Control_L move $x $y down 1 move $((x + 20)) $((y + 20)) move $2 $3 wait 800 move $4 $5 wait 800 up 1 keyup Control+Control_L &
    DR=$!
}
CFG=/tmp/fbwl-tabdragtest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.screen0.focusModel: ClickToFocus\n' $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5
. /tmp/fbwl-headless.env
CSD_TITLE=one WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 & C1=$!
sleep 0.5; $H remote "MoveTo 50 50" >/dev/null
CSD_TITLE=two WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 & C2=$!
sleep 0.5; $H remote "MoveTo 600 300" >/dev/null; sleep 0.3
check "not dragging" "$($H remote _tabdrag)" none

# one over two, then over the desktop; let go over the desktop
tabdrag one $(( $(gx two) + 150 )) $(( $(gy two) + 100 )) 700 80
sleep 0.5
check "over another window: attach to it" "$(drag kind) $(drag target)" "attach two"
check "the outline is that window" "$(drag outline)" "$(wfield two geom)"
check "the dragged tab is shown" "$(drag ghost)" 1
sleep 0.8
check "over the desktop, its only tab: the window moves" "$(drag kind) $(drag outline | cut -d, -f1-2)" "move 700,80"
wait $DR; sleep 0.3
check "let go: the window is there" "$(gx one),$(gy one)" "700,80"
check "the outline and the tab gone" "$($H remote _tabdrag)" none

# over its own window: nowhere; let go over two: attached
tabdrag one $(( $(gx one) + 100 )) $(( $(gy one) + 100 )) $(( $(gx two) + 150 )) $(( $(gy two) + 100 ))
sleep 0.5
check "over its own window: nowhere" "$(drag kind) $(drag outline)" "nowhere "
wait $DR; sleep 0.3
check "let go over two: a tab of it (the window shows the new tab)" "$(wfield one tabs)" 2

# a tab dragged out of the window with both: over the desktop its own window, there
tabdrag one 150 500 150 500
sleep 0.5
check "a tab over the desktop: detach" "$(drag kind) $(drag outline | cut -d, -f1-2)" "detach 150,500"
wait $DR; sleep 0.3
check "let go: two windows again" "$($H remote _windows | grep -c .)" 2

kill $C1 $C2 2>/dev/null; wait $C1 $C2 2>/dev/null; sleep 0.3

# along its own tabs: moved there, a marker between the tabs shows where
tabs() { $H remote _windows | awk -F'\t' -v t="title=$1" '{ok=0; v=""; for (i=1;i<=NF;i++) { if ($i==t) ok=1; if (index($i,"tabtitles=")==1) v=substr($i,11) } if (ok) print v}'; }
for t in a b c; do CSD_TITLE=$t WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 & sleep 0.4; done
$H remote "Attach (class=csd)" >/dev/null; sleep 0.3
$H remote "MoveTo 100 100" >/dev/null; sleep 0.3
ACT=$($H remote _windows | awk -F'\t' '{ for (i=1;i<=NF;i++) if (index($i,"title=")==1) print substr($i,7) }' | head -1)
ORDER=$(tabs "$ACT")
check "three tabs" "$(echo "$ORDER" | tr '|' '\n' | grep -c .)" 3
T0=$(echo "$ORDER" | cut -d'|' -f1); T1=$(echo "$ORDER" | cut -d'|' -f2); T2=$(echo "$ORDER" | cut -d'|' -f3)
x=$(gx "$ACT"); y=$(gy "$ACT")
I keydown Control+Control_L move $((x + 40)) $((y + 8)) down 1 move $((x + 44)) $((y + 9)) wait 600 move $((x + 225)) $((y + 8)) wait 800 up 1 keyup Control+Control_L & DR=$!
sleep 0.4
check "beside itself: nowhere" "$(drag kind)" nowhere
sleep 0.7
check "at the end of its own tabs: reorder there" "$(drag kind) $(drag pos)" "reorder 3"
wait $DR; sleep 0.3
check "let go: the first tab is last" "$(tabs "$T0")" "$T1|$T2|$T0"
check "and it is the active one" "$($H remote _windows | grep -c "title=$T0")" 1
# another window between the first two tabs
CSD_TITLE=d WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 & sleep 0.5
$H remote "MoveTo 600 400" >/dev/null; sleep 0.3
tabdrag d $((x + 95)) $((y + 8)) $((x + 95)) $((y + 8))
sleep 0.5
check "over another window's tabs: attach there" "$(drag kind) $(drag pos)" "attach 1"
wait $DR; sleep 0.3
check "let go: between the first two" "$(tabs d)" "$T1|d|$T2|$T0"

pkill -f "csd-client 120" 2>/dev/null; sleep 0.3

# a window without decorations (like Steam) that gets a tab shows its
# titlebar (the tabs are in it); alone again it has none
CSD_TITLE=nodeco WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 & sleep 0.5
$H remote "MacroCmd {MoveTo 100 100} {SetDecor NONE}" >/dev/null; sleep 0.3
H0=$(wfield nodeco geom | cut -dx -f2)
CSD_TITLE=term WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 & sleep 0.5
$H remote "MoveTo 600 300" >/dev/null; sleep 0.3
tabdrag term 200 200 200 200
wait $DR; sleep 0.3
H1=$(wfield term geom | cut -dx -f2)
check "no decorations, a tab dropped in: a titlebar with both" "$(wfield term tabs) $([ "$H1" -gt "$H0" ] && echo higher)" "2 higher"
check "the tabs: the other one reachable" "$(tabs term | tr '|' '\n' | sort | tr '\n' ' ')" "nodeco term "
GRAB=200 tabdrag term 700 120 700 120 # its second tab (term)
wait $DR; sleep 0.3
check "alone again: no titlebar" "$(wfield nodeco geom | cut -dx -f2)" "$H0"
check "the tab out of it: decorated as it wants" "$([ "$(wfield term geom | cut -dx -f2)" -gt "$H0" ] && echo decorated)" decorated

pkill -f "csd-client 120" 2>/dev/null
$H stop >/dev/null 2>&1; sleep 0.5
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer' /tmp/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all tab drag tests passed"
exit $fail
