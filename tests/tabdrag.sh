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
. tests/lib/wait.sh
wfield() { $H remote _windows | awk -F'\t' -v t="title=$1" -v f="$2" '{ok=0; v=""; for (i=1;i<=NF;i++) { if ($i==t) ok=1; if (index($i,f"=")==1) v=substr($i,length(f)+2) } if (ok) print v}'; }
drag() { $H remote _tabdrag | tr '\t' '\n' | sed -n "s/^$1=//p"; }
gx() { wfield "$1" geom | cut -d, -f1; }
gy() { wfield "$1" geom | cut -d, -f2; }
# Control+drag from the titlebar of $1 (GRAB pixels from its left, default 40) to $2,$3 then $4,$5 (each held 0.8 s), let go there;
# in the background: the checks wait for each place's state while it is held
tabdrag() {
    x=$(( $(gx "$1") + ${GRAB:-40} )); y=$(( $(gy "$1") + 8 ))
    I keydown Control+Control_L move $x $y down 1 move $((x + 20)) $((y + 20)) move $2 $3 wait 800 move $4 $5 wait 800 up 1 keyup Control+Control_L &
    DR=$!
}
CFG=/tmp/fbwl-tabdragtest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.screen0.focusModel: ClickToFocus\n' $CFG > $CFG/init
tb_visible() { $H remote _toolbar | cut -f1; }
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
wait_for visible=1 tb_visible >/dev/null
. /tmp/fbwl-headless.env
# a new window takes the focus: then MoveTo moves it
focused_title() { $H remote _windows | awk -F'\t' '$3=="focused=1" { for (i=1;i<=NF;i++) if (index($i,"title=")==1) print substr($i,7) }'; }
windows() { $H remote _windows | grep -c .; }
kind_target() { echo "$(drag kind) $(drag target)"; }
kind_at() { echo "$(drag kind) $(drag outline | cut -d, -f1-2)"; }
kind_outline() { echo "$(drag kind) $(drag outline)"; }
kind_pos() { echo "$(drag kind) $(drag pos)"; }
at() { echo "$(gx "$1"),$(gy "$1")"; }
CSD_TITLE=one WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 & C1=$!
wait_for one focused_title >/dev/null; $H remote "MoveTo 50 50" >/dev/null
CSD_TITLE=two WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 & C2=$!
wait_for two focused_title >/dev/null; $H remote "MoveTo 600 300" >/dev/null
check "not dragging" "$($H remote _tabdrag)" none

# one over two, then over the desktop; let go over the desktop
tabdrag one $(( $(gx two) + 150 )) $(( $(gy two) + 100 )) 700 80
check "over another window: attach to it" "$(wait_for "attach two" kind_target)" "attach two"
check "the outline is that window" "$(drag outline)" "$(wfield two geom)"
check "the dragged tab is shown" "$(drag ghost)" 1
check "over the desktop, its only tab: the window moves" "$(wait_for "move 700,80" kind_at)" "move 700,80"
wait $DR
check "let go: the window is there" "$(wait_for 700,80 at one)" "700,80"
check "the outline and the tab gone" "$($H remote _tabdrag)" none

# over its own window: nowhere; let go over two: attached
tabdrag one $(( $(gx one) + 100 )) $(( $(gy one) + 100 )) $(( $(gx two) + 150 )) $(( $(gy two) + 100 ))
check "over its own window: nowhere" "$(wait_for "nowhere " kind_outline)" "nowhere "
wait $DR
check "let go over two: a tab of it (the window shows the new tab)" "$(wait_for 2 wfield one tabs)" 2

# a tab dragged out of the window with both: over the desktop its own window, there
tabdrag one 150 500 150 500
check "a tab over the desktop: detach" "$(wait_for "detach 150,500" kind_at)" "detach 150,500"
wait $DR
check "let go: two windows again" "$(wait_for 2 windows)" 2

kill $C1 $C2 2>/dev/null; wait $C1 $C2 2>/dev/null
wait_for 0 windows >/dev/null

# along its own tabs: moved there, a marker between the tabs shows where
tabs() { $H remote _windows | awk -F'\t' -v t="title=$1" '{ok=0; v=""; for (i=1;i<=NF;i++) { if ($i==t) ok=1; if (index($i,"tabtitles=")==1) v=substr($i,11) } if (ok) print v}'; }
for t in a b c; do CSD_TITLE=$t WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 & wait_for $t focused_title >/dev/null; done
$H remote "Attach (class=csd)" >/dev/null
wait_for 1 windows >/dev/null
$H remote "MoveTo 100 100" >/dev/null
ACT=$($H remote _windows | awk -F'\t' '{ for (i=1;i<=NF;i++) if (index($i,"title=")==1) print substr($i,7) }' | head -1)
wait_for 100,100 at "$ACT" >/dev/null
ORDER=$(tabs "$ACT")
check "three tabs" "$(echo "$ORDER" | tr '|' '\n' | grep -c .)" 3
T0=$(echo "$ORDER" | cut -d'|' -f1); T1=$(echo "$ORDER" | cut -d'|' -f2); T2=$(echo "$ORDER" | cut -d'|' -f3)
x=$(gx "$ACT"); y=$(gy "$ACT")
I keydown Control+Control_L move $((x + 40)) $((y + 8)) down 1 move $((x + 44)) $((y + 9)) wait 600 move $((x + 225)) $((y + 8)) wait 800 up 1 keyup Control+Control_L & DR=$!
check "beside itself: nowhere" "$(wait_for nowhere drag kind)" nowhere
check "at the end of its own tabs: reorder there" "$(wait_for "reorder 3" kind_pos)" "reorder 3"
wait $DR
check "let go: the first tab is last" "$(wait_for "$T1|$T2|$T0" tabs "$T0")" "$T1|$T2|$T0"
check "and it is the active one" "$($H remote _windows | grep -c "title=$T0")" 1
# another window between the first two tabs
CSD_TITLE=d WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 &
wait_for d focused_title >/dev/null
$H remote "MoveTo 600 400" >/dev/null
wait_for 600,400 at d >/dev/null
tabdrag d $((x + 95)) $((y + 8)) $((x + 95)) $((y + 8))
check "over another window's tabs: attach there" "$(wait_for "attach 1" kind_pos)" "attach 1"
wait $DR
check "let go: between the first two" "$(wait_for "$T1|d|$T2|$T0" tabs d)" "$T1|d|$T2|$T0"

pkill -f "csd-client 120" 2>/dev/null
wait_for 0 windows >/dev/null

# a window without decorations (like Steam) that gets a tab shows its
# titlebar (the tabs are in it); alone again it has none
height() { wfield "$1" geom | cut -dx -f2; }
CSD_TITLE=nodeco WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 &
wait_for nodeco focused_title >/dev/null
H_DECO=$(height nodeco)
$H remote "MacroCmd {MoveTo 100 100} {SetDecor NONE}" >/dev/null
undecorated() { [ "$(height nodeco)" -lt "$H_DECO" ] && echo yes || echo no; }
wait_for yes undecorated >/dev/null
H0=$(height nodeco)
CSD_TITLE=term WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 &
wait_for term focused_title >/dev/null
$H remote "MoveTo 600 300" >/dev/null
wait_for 600,300 at term >/dev/null
tabdrag term 200 200 200 200
wait $DR
tabs_higher() { H1=$(height term); echo "$(wfield term tabs) $([ "$H1" -gt "$H0" ] && echo higher)"; }
check "no decorations, a tab dropped in: a titlebar with both" "$(wait_for "2 higher" tabs_higher)" "2 higher"
check "the tabs: the other one reachable" "$(tabs term | tr '|' '\n' | sort | tr '\n' ' ')" "nodeco term "
GRAB=200 tabdrag term 700 120 700 120 # its second tab (term)
wait $DR
check "alone again: no titlebar" "$(wait_for "$H0" height nodeco)" "$H0"
check "the tab out of it: decorated as it wants" "$([ "$(height term)" -gt "$H0" ] && echo decorated)" decorated

pkill -f "csd-client 120" 2>/dev/null
running() { pgrep -f 'build[^ ]*/fluxbox-wayland -d' >/dev/null && echo running || echo exited; }
$H stop >/dev/null 2>&1; wait_for exited running >/dev/null
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer' /tmp/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all tab drag tests passed"
exit $fail
