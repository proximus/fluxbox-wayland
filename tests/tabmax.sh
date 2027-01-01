#!/bin/sh
# tabmax.sh - sizes of windows and their tabs: the window's size is ours and
# a client's own size counts only once it has answered every size it was
# sent (an old picture does not undo ours). A slow client maximized or
# unmaximized: the frame changes when it has drawn at the new size (the
# window's background, blue here, does not show meanwhile). The tabs of a
# maximized window that was then resized: a tab that becomes active with an
# old picture (hidden during the resize) does not make the window that size
# again; the tab before covers it until it has drawn, also when the pointer
# goes on across the tabs. A tab that joins has the window's states. A tab
# not shown draws the window's new size (it is called back until it has).
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
# a field of the window that has that field (title=slow, tabs=3)
wf() { $H remote _windows | awk -F'\t' -v t="$1" -v f="$2" '{ok=0; v=""; for (i=1;i<=NF;i++) { if ($i==t) ok=1; if (index($i,f"=")==1) v=substr($i,length(f)+2) } if (ok) print v}' | head -1; }
wgeom() { wf "$1" geom; }
# how many of its tabs have not drawn every size they were sent
configuring() { wf "$1" configuring; }
# maximized or not, and that count
maxconf() { echo "$(wf "$1" max) $(configuring "$1")"; }
# that count and its frame
settled() { echo "$(configuring "$1") $(wgeom "$1")"; }
focused() { $H remote _windows | awk -F'\t' '$3=="focused=1" { for (i=1;i<=NF;i++) if (index($i,"title=")==1) print substr($i,7) }'; }
csd_windows() { $H remote _windows | grep -c 'app=csd'; }
# REDRAWN WINDOW GEOM [N]: all but N of its tabs (default 0) have drawn
# every size they were sent and its frame is no longer GEOM
redrawn() { [ "$(configuring "$1")" = "${3:-0}" ] && [ "$(wgeom "$1")" != "$2" ]; }
# blue pixels in the screenshot (every 7th): the window's background showing
blue() {
    . $FBWL_RUN/fbwl-headless.env
    WAYLAND_DISPLAY=$WAYLAND_DISPLAY grim -t ppm $FBWL_RUN/fbwl-tabmax.ppm
    python3 - $FBWL_RUN/fbwl-tabmax.ppm <<'PY'
import sys
data = open(sys.argv[1], 'rb').read(); parts = data.split(maxsplit=4)
W, H = int(parts[1]), int(parts[2]); px = parts[4]
n = 0
for i in range(0, W * H * 3, 3 * 7):
    if px[i] < 40 and px[i + 1] < 40 and px[i + 2] > 200:
        n += 1
print(n)
PY
}
CFG=$FBWL_RUN/fbwl-tabmaxtest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'window.frame.focusColor: #0000ff\nwindow.frame.unfocusColor: #0000ff\n' > $CFG/style
printf 'session.menuFile: %s/menu\nsession.styleFile: %s/style\nsession.screen0.tabFocusModel: SloppyTabFocus\n' $CFG $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
. $FBWL_RUN/fbwl-headless.env

# --- one slow window maximized and unmaximized
CSD_TITLE=slowmax CSD_DELAY=1000 WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 90 0 & CLIENTS="$CLIENTS $!";
wait_for slowmax focused >/dev/null
$H remote "MoveTo 100 100" >/dev/null
wait_for 0 configuring title=slowmax >/dev/null
G0=$(wgeom title=slowmax)
# a quarter of its second: what shows while it draws
$H remote "Maximize" >/dev/null; sleep 0.25
check "maximizing a slow program: no background meanwhile" "$(blue)" 0
check "the frame waits for its picture" "$(wgeom title=slowmax)" "$G0"
wait_until redrawn title=slowmax "$G0"
GM=$(wgeom title=slowmax)
check "then maximized, at the maximized size" "$([ "$GM" != "$G0" ] && echo yes)" yes
sleep 1 # nothing undoes it afterwards
check "and it stays maximized" "$(wgeom title=slowmax)" "$GM"
$H remote "Maximize" >/dev/null; sleep 0.25
check "unmaximizing it: no background meanwhile" "$(blue)" 0
check "then its size before" "$(wait_for "0 $G0" settled title=slowmax)" "0 $G0"
kill $CLIENTS 2>/dev/null; CLIENTS=; wait_for 0 csd_windows >/dev/null

# --- a maximized window of tabs, resized, its tabs switched
CSD_TITLE=slow CSD_DELAY=1500 WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 90 0 & CLIENTS="$CLIENTS $!"; wait_for slow focused >/dev/null
CSD_TITLE=fast2 WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 90 0 & CLIENTS="$CLIENTS $!"; wait_for fast2 focused >/dev/null
CSD_TITLE=fast WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 90 0 & CLIENTS="$CLIENTS $!"; wait_for fast focused >/dev/null
$H remote "Attach (class=csd)" >/dev/null
# all of them drawn at the maximized size
$H remote "Maximize" >/dev/null; wait_for "1 0" maxconf tabs=3 >/dev/null
MAXG=$(wgeom tabs=3)
x=$(echo "$MAXG" | cut -d, -f1); y=$(echo "$MAXG" | cut -d, -f2); w=$(echo "$MAXG" | cut -d, -f3 | cut -dx -f1); h=$(echo "$MAXG" | cut -dx -f2)
# smaller by its bottom right corner (Alt + right drag): no longer maximized
I keydown Mod1+Alt_L move $((x + w - 20)) $((y + h - 20)) down 3 move $((x + w - 200)) $((y + h - 150)) move $((x + w - 400)) $((y + h - 300)) up 3 keyup Mod1+Alt_L
# the active tab has drawn at the new size (the slow one has not yet)
wait_until redrawn tabs=3 "$MAXG" 1
SMALL=$(wgeom tabs=3)
check "resized: smaller than maximized" "$([ "$SMALL" != "$MAXG" ] && echo yes)" yes
# on across the tabs at once: the slow one still has its maximized picture
$H remote "NextTab" >/dev/null; sleep 0.1
$H remote "NextTab" >/dev/null; sleep 0.1
$H remote "NextTab" >/dev/null; sleep 0.2
check "tabs switched with an old picture among them: the window keeps its size" "$(wgeom tabs=3)" "$SMALL"
check "and no background shows" "$(blue)" 0
check "the slow tab has drawn: still that size" "$(wait_for "0 $SMALL" settled tabs=3)" "0 $SMALL"
$H remote "NextTab" >/dev/null; wait_for 0 configuring tabs=3 >/dev/null
$H remote "NextTab" >/dev/null; wait_for 0 configuring tabs=3 >/dev/null
check "back and forth: still that size" "$(wgeom tabs=3)" "$SMALL"
kill $CLIENTS 2>/dev/null; CLIENTS=; wait_for 0 csd_windows >/dev/null

# a tab that joins a maximized window is told it is maximized (a terminal
# that was not kept whole lines: a gap above the toolbar), and one dragged
# out of it that it no longer is
CSD_TITLE=big WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 90 0 & CLIENTS="$CLIENTS $!"; wait_for big focused >/dev/null
$H remote "Maximize" >/dev/null; wait_for "1 0" maxconf title=big >/dev/null
CSD_TITLE=joins CSD_STATES=1 WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 90 0 > $CFG/states.out & CLIENTS="$CLIENTS $!"; wait_for joins focused >/dev/null
$H remote "MoveTo 300 300" >/dev/null; wait_for 0 configuring title=joins >/dev/null
states() { tail -1 $CFG/states.out; }
check "a new window: not maximized" "$(wait_for "states: max=0 full=0" states)" "states: max=0 full=0"
G=$(wgeom title=big); jg=$(wgeom title=joins)
I keydown Control+Control_L move $(( $(echo $jg | cut -d, -f1) + 40 )) $(( $(echo $jg | cut -d, -f2) + 8 )) down 1 move 500 400 move $(( $(echo $G | cut -d, -f1) + 1000 )) $(( $(echo $G | cut -d, -f2) + 600 )) up 1 keyup Control+Control_L
check "joined the maximized window: told it is maximized" "$(wait_for "states: max=1 full=0" states)" "states: max=1 full=0"
wait_for "1 0" maxconf tabs=2 >/dev/null
G=$(wgeom tabs=2)
# its tab (the first or the second half of the titlebar) dropped on the\n# toolbar: the maximized window covers the rest, there is no desktop
first=$($H remote _windows | awk -F'\t' '/tabs=2/ { for (i=1;i<=NF;i++) if (index($i,"tabtitles=")==1) print substr($i,11) }' | cut -d'|' -f1)
gw=$(echo $G | cut -d, -f3 | cut -dx -f1)
if [ "$first" = joins ]; then tx=$((gw / 4)); else tx=$((gw * 3 / 4)); fi
I keydown Control+Control_L move $(( $(echo $G | cut -d, -f1) + tx )) $(( $(echo $G | cut -d, -f2) + 8 )) down 1 move 600 400 move 600 710 up 1 keyup Control+Control_L
check "dragged out again: told it no longer is" "$(wait_for "states: max=0 full=0" states)" "states: max=0 full=0"
wait_for 0 configuring title=joins >/dev/null
check "and it has its own size again, not the maximized one" "$(wgeom title=joins | cut -d, -f3)" "$(echo $jg | cut -d, -f3)"
kill $CLIENTS 2>/dev/null; CLIENTS=
wait_for 0 csd_windows >/dev/null

# --- a tab not shown follows the window's size: it is called back (frame
# callbacks) while it has a size it has not drawn. A program that draws
# only then (GTK) laid itself out only when shown again: gnome-terminal then
# asked for its rows and columns of the maximized window, and the group
# jumped back to that size.
for t in fa fb; do
    CSD_TITLE=$t CSD_FRAMES=1 WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 90 0 & CLIENTS="$CLIENTS $!"
    wait_for $t focused >/dev/null
done
$H remote "Attach (title=fa|fb)" >/dev/null
check "the two in one window" "$(wait_for 1 sh -c "$H remote _windows | grep -c tabs=2")" 1
wait_for 0 configuring tabs=2 >/dev/null
$H remote "ResizeTo 420 310" >/dev/null
check "a tab not shown draws the window's new size" "$(wait_for 0 configuring tabs=2)" 0
kill $CLIENTS 2>/dev/null; CLIENTS=
stopped
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer' $FBWL_RUN/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all tab maximize tests passed"
exit $fail
