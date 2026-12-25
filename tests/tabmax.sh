#!/bin/sh
# tabmax.sh - sizes of windows and their tabs: the window's size is ours and
# a client's own size counts only once it has answered every size it was
# sent (an old picture does not undo ours). A slow client maximized or
# unmaximized: the frame changes when it has drawn at the new size (the
# window's background, blue here, does not show meanwhile). The tabs of a
# maximized window that was then resized: a tab that becomes active with an
# old picture (hidden during the resize) does not make the window that size
# again; the tab before covers it until it has drawn, also when the pointer
# goes on across the tabs. A tab that joins has the window's states.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
wgeom() { $H remote _windows | awk -F'\t' -v t="$1" '{ok=0; g=""; for (i=1;i<=NF;i++) { if (index($i,t)==1) ok=1; if (index($i,"geom=")==1) g=substr($i,6) } if (ok) print g}' | head -1; }
# blue pixels in the screenshot (every 7th): the window's background showing
blue() {
    . /tmp/fbwl-headless.env
    WAYLAND_DISPLAY=$WAYLAND_DISPLAY grim -t ppm /tmp/fbwl-tabmax.ppm
    python3 - /tmp/fbwl-tabmax.ppm <<'PY'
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
CFG=/tmp/fbwl-tabmaxtest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'window.frame.focusColor: #0000ff\nwindow.frame.unfocusColor: #0000ff\n' > $CFG/style
printf 'session.menuFile: %s/menu\nsession.styleFile: %s/style\nsession.screen0.tabFocusModel: SloppyTabFocus\n' $CFG $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5
. /tmp/fbwl-headless.env

# --- one slow window maximized and unmaximized
CSD_TITLE=slowmax CSD_DELAY=1000 WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 90 0 & sleep 0.6
$H remote "MoveTo 100 100" >/dev/null; sleep 0.3
G0=$(wgeom title=slowmax)
$H remote "Maximize" >/dev/null; sleep 0.25
check "maximizing a slow program: no background meanwhile" "$(blue)" 0
check "the frame waits for its picture" "$(wgeom title=slowmax)" "$G0"
sleep 1.3
GM=$(wgeom title=slowmax)
check "then maximized, at the maximized size" "$([ "$GM" != "$G0" ] && echo yes)" yes
sleep 1
check "and it stays maximized" "$(wgeom title=slowmax)" "$GM"
$H remote "Maximize" >/dev/null; sleep 0.25
check "unmaximizing it: no background meanwhile" "$(blue)" 0
sleep 1.3
check "then its size before" "$(wgeom title=slowmax)" "$G0"
pkill -f "csd-client 90" 2>/dev/null; sleep 0.3

# --- a maximized window of tabs, resized, its tabs switched
CSD_TITLE=slow CSD_DELAY=1500 WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 90 0 & sleep 0.5
CSD_TITLE=fast2 WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 90 0 & sleep 0.5
CSD_TITLE=fast WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 90 0 & sleep 0.5
$H remote "Attach (class=csd)" >/dev/null; sleep 0.3
$H remote "Maximize" >/dev/null; sleep 2.5 # all of them drawn at the maximized size
MAXG=$(wgeom tabs=3)
x=$(echo "$MAXG" | cut -d, -f1); y=$(echo "$MAXG" | cut -d, -f2); w=$(echo "$MAXG" | cut -d, -f3 | cut -dx -f1); h=$(echo "$MAXG" | cut -dx -f2)
# smaller by its bottom right corner (Alt + right drag): no longer maximized
I keydown Mod1+Alt_L move $((x + w - 20)) $((y + h - 20)) down 3 move $((x + w - 200)) $((y + h - 150)) move $((x + w - 400)) $((y + h - 300)) up 3 keyup Mod1+Alt_L
sleep 0.4
SMALL=$(wgeom tabs=3)
check "resized: smaller than maximized" "$([ "$SMALL" != "$MAXG" ] && echo yes)" yes
# on across the tabs at once: the slow one still has its maximized picture
$H remote "NextTab" >/dev/null; sleep 0.1
$H remote "NextTab" >/dev/null; sleep 0.1
$H remote "NextTab" >/dev/null; sleep 0.2
check "tabs switched with an old picture among them: the window keeps its size" "$(wgeom tabs=3)" "$SMALL"
check "and no background shows" "$(blue)" 0
sleep 2
check "the slow tab has drawn: still that size" "$(wgeom tabs=3)" "$SMALL"
$H remote "NextTab" >/dev/null; sleep 0.3
$H remote "NextTab" >/dev/null; sleep 0.3
check "back and forth: still that size" "$(wgeom tabs=3)" "$SMALL"
pkill -f "csd-client 90" 2>/dev/null; sleep 0.3

# a tab that joins a maximized window is told it is maximized (a terminal
# that was not kept whole lines: a gap above the toolbar), and one dragged
# out of it that it no longer is
CSD_TITLE=big WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 90 0 & sleep 0.5
$H remote "Maximize" >/dev/null; sleep 0.5
CSD_TITLE=joins CSD_STATES=1 WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 90 0 > $CFG/states.out & sleep 0.5
$H remote "MoveTo 300 300" >/dev/null; sleep 0.3
check "a new window: not maximized" "$(tail -1 $CFG/states.out)" "states: max=0 full=0"
G=$(wgeom title=big); jg=$(wgeom title=joins)
I keydown Control+Control_L move $(( $(echo $jg | cut -d, -f1) + 40 )) $(( $(echo $jg | cut -d, -f2) + 8 )) down 1 move 500 400 move $(( $(echo $G | cut -d, -f1) + 1000 )) $(( $(echo $G | cut -d, -f2) + 600 )) up 1 keyup Control+Control_L
sleep 0.5
check "joined the maximized window: told it is maximized" "$(tail -1 $CFG/states.out)" "states: max=1 full=0"
G=$(wgeom tabs=2)
# its tab (the first or the second half of the titlebar) dropped on the\n# toolbar: the maximized window covers the rest, there is no desktop
first=$($H remote _windows | awk -F'\t' '/tabs=2/ { for (i=1;i<=NF;i++) if (index($i,"tabtitles=")==1) print substr($i,11) }' | cut -d'|' -f1)
gw=$(echo $G | cut -d, -f3 | cut -dx -f1)
if [ "$first" = joins ]; then tx=$((gw / 4)); else tx=$((gw * 3 / 4)); fi
I keydown Control+Control_L move $(( $(echo $G | cut -d, -f1) + tx )) $(( $(echo $G | cut -d, -f2) + 8 )) down 1 move 600 400 move 600 710 up 1 keyup Control+Control_L
sleep 0.5
check "dragged out again: told it no longer is" "$(tail -1 $CFG/states.out)" "states: max=0 full=0"
check "and it has its own size again, not the maximized one" "$(wgeom title=joins | cut -d, -f3)" "$(echo $jg | cut -d, -f3)"
pkill -f "csd-client 90" 2>/dev/null
$H stop >/dev/null 2>&1; sleep 0.5
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer' /tmp/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all tab maximize tests passed"
exit $fail
