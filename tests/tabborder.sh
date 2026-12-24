#!/bin/sh
# tabborder.sh - a line between the tabs in the titlebar
# (window.tab.border.width/color; without a colour the window's border
# colour), only with more than one tab.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
wfield() { $H remote _windows | awk -F'\t' -v t="$1" -v f="$2" '{ok=0; v=""; for (i=1;i<=NF;i++) { if (index($i,t)==1) ok=1; if (index($i,f"=")==1) v=substr($i,length(f)+2) } if (ok) print v}' | head -1; }
# red pixels in the row through the middle of the titlebar of the window at geom $1
redrow() {
    . /tmp/fbwl-headless.env
    WAYLAND_DISPLAY=$WAYLAND_DISPLAY grim -t ppm /tmp/fbwl-tabborder.ppm
    python3 - /tmp/fbwl-tabborder.ppm "$1" <<'PY'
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
CFG=/tmp/fbwl-tabbordertest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'window.tab.border.width: 2\nwindow.tab.border.color: #ff0000\nwindow.title.height: 20\n' > $CFG/style
printf 'session.menuFile: %s/menu\nsession.styleFile: %s/style\n' $CFG $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5
. /tmp/fbwl-headless.env
CSD_TITLE=alone WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 60 0 & A=$!
sleep 0.5; $H remote "MoveTo 50 400" >/dev/null; sleep 0.4
check "one tab: no line" "$(redrow "$(wfield title=alone geom)")" 0
kill $A; wait $A 2>/dev/null; sleep 0.3
for t in a b c; do CSD_TITLE=$t WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 60 0 & sleep 0.4; done
$H remote "Attach (class=csd)" >/dev/null; sleep 0.3
$H remote "MoveTo 100 100" >/dev/null; sleep 0.4
check "three tabs: two lines 2 pixels wide" "$(redrow "$(wfield tabs=3 geom)")" 4
pkill -f "csd-client 60" 2>/dev/null
$H stop >/dev/null 2>&1; sleep 0.5
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer' /tmp/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all tab border tests passed"
exit $fail
