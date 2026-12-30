#!/bin/sh
# tabborder.sh - a line between the tabs in the titlebar
# (window.tab.border.width/color; without a colour the window's border
# colour), only with more than one tab. A tab that joins is shown once it
# has drawn at the window's size; until then the tab before covers it.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
wfield() { $H remote _windows | awk -F'\t' -v t="$1" -v f="$2" '{ok=0; v=""; for (i=1;i<=NF;i++) { if (index($i,t)==1) ok=1; if (index($i,f"=")==1) v=substr($i,length(f)+2) } if (ok) print v}' | head -1; }
# red pixels in the row through the middle of the titlebar of the window at geom $1
redrow() {
    . $FBWL_RUN/fbwl-headless.env
    WAYLAND_DISPLAY=$WAYLAND_DISPLAY grim -t ppm $FBWL_RUN/fbwl-tabborder.ppm
    python3 - $FBWL_RUN/fbwl-tabborder.ppm "$1" <<'PY'
import sys
data = open(sys.argv[1], 'rb').read(); parts = data.split(maxsplit=4)
W, H = int(parts[1]), int(parts[2]); px = parts[4]
x, y, wh = sys.argv[2].split(','); w = int(wh.split('x')[0]); x = int(x); y = int(y)
row = y + 9
n = 0
for xx in range(x, min(W, x + w)):
    i = (row * W + xx) * 3
    r, g, b = px[i], px[i + 1], px[i + 2]
    if r > 200 and g < 40 and b < 40:
        n += 1
print(n)
PY
}
. tests/lib/wait.sh
. tests/lib/fbwl.sh
focused() { $H remote _windows | awk -F'\t' '$3=="focused=1" { for (i=1;i<=NF;i++) if (index($i,"title=")==1) print substr($i,7) }'; }
csd_windows() { $H remote _windows | grep -c 'app=csd'; }
# drawn: every tab of the window answered the sizes it was sent
drawn() { wait_for 0 wfield "$1" configuring >/dev/null; }
CFG=$FBWL_RUN/fbwl-tabbordertest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'window.tab.border.width: 2\nwindow.tab.border.color: #ff0000\nwindow.title.height: 20\n' > $CFG/style
printf 'session.menuFile: %s/menu\nsession.styleFile: %s/style\n' $CFG $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
. $FBWL_RUN/fbwl-headless.env
CSD_TITLE=alone WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 60 0 & CLIENTS="$CLIENTS $!"; A=$!
wait_for alone focused >/dev/null; $H remote "MoveTo 50 400" >/dev/null
check "one tab: no line" "$(redrow "$(wfield title=alone geom)")" 0
kill $A; wait $A 2>/dev/null; wait_for 0 csd_windows >/dev/null
for t in a b c; do CSD_TITLE=$t WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 60 0 & CLIENTS="$CLIENTS $!"; wait_for $t focused >/dev/null; done
$H remote "Attach (class=csd)" >/dev/null
$H remote "MoveTo 100 100" >/dev/null; drawn tabs=3
check "three tabs: two lines 2 pixels wide" "$(redrow "$(wfield tabs=3 geom)")" 4
kill $CLIENTS 2>/dev/null; CLIENTS=; wait_for 0 csd_windows >/dev/null

# a tab that joins and takes a while to draw at the window's size (gnome-
# terminal): the tab before covers it, the window's background (blue here)
# does not show
blue() {
    . $FBWL_RUN/fbwl-headless.env
    WAYLAND_DISPLAY=$WAYLAND_DISPLAY grim -t ppm $FBWL_RUN/fbwl-cover.ppm
    python3 - $FBWL_RUN/fbwl-cover.ppm "$1" <<'PY'
import sys
data = open(sys.argv[1], 'rb').read(); parts = data.split(maxsplit=4)
W, H = int(parts[1]), int(parts[2]); px = parts[4]
x, y, wh = sys.argv[2].split(','); w, h = (int(v) for v in wh.split('x')); x = int(x); y = int(y)
n = 0
for yy in range(y + 30, min(H, y + h - 10), 4):
    for xx in range(x + 10, min(W, x + w - 10), 4):
        i = (yy * W + xx) * 3
        if px[i] < 40 and px[i + 1] < 40 and px[i + 2] > 200:
            n += 1
print(n)
PY
}
printf 'window.frame.focusColor: #0000ff\nwindow.tab.border.width: 0\n' >> $CFG/style
reconfigure
CSD_TITLE=slow CSD_DELAY=1500 WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 60 0 & CLIENTS="$CLIENTS $!"; wait_for slow focused >/dev/null
$H remote "MoveTo 900 300" >/dev/null
# the big one focused last: the slow one joins its window (Attach gathers
# in the window focused most recently) and must draw at its size
CSD_TITLE=big WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 60 0 & CLIENTS="$CLIENTS $!"; wait_for big focused >/dev/null
$H remote "MacroCmd {MoveTo 100 100} {ResizeTo 700 450}" >/dev/null; drawn title=big
G=$(wfield title=big geom)
# Control+drag the slow one's titlebar onto the big one: it joins and is the active tab
sx=$(wfield title=slow geom | cut -d, -f1); sy=$(wfield title=slow geom | cut -d, -f2)
bx=$(echo "$G" | cut -d, -f1); by=$(echo "$G" | cut -d, -f2)
I keydown Control+Control_L move $((sx + 40)) $((sy + 8)) down 1 move $((sx + 60)) $((sy + 30)) move $((bx + 300)) $((by + 200)) up 1 keyup Control+Control_L
sleep 0.05
check "a slow tab joined: no background in the window meanwhile" "$(blue "$G")" 0
drawn title=slow # its 1.5 s
check "then the new tab at the window's size" "$(blue "$G") $(wfield title=slow tabs)" "0 2"
kill $CLIENTS 2>/dev/null; CLIENTS=
stopped
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer' $FBWL_RUN/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all tab border tests passed"
exit $fail
