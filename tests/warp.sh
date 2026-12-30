#!/bin/sh
# warp.sh - workspace warping (session.screen0.workspacewarping): a window
# dragged across the right (left) screen edge goes to the next (previous)
# workspace and comes in from the other edge with the pointer, on the screen.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
wfield() { $H remote _windows | awk -F'\t' -v t="title=$1" -v f="$2" '{ok=0; v=""; for (i=1;i<=NF;i++) { if ($i==t) ok=1; if (index($i,f"=")==1) v=substr($i,length(f)+2) } if (ok) print v}'; }
cur() { $H remote _workspace | head -1 | tr '\t' '\n' | sed -n 's/^current=//p'; }
CFG=$FBWL_RUN/fbwl-warptest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.screen0.workspaces: 4\nsession.screen0.workspacewarping: true\n' $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5
. $FBWL_RUN/fbwl-headless.env
W=$($H remote _outputs | head -1 | cut -f2 | cut -d, -f3 | cut -dx -f1)
CSD_TITLE=term WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 60 0 & C=$!
sleep 0.5; $H remote "MoveTo $((W - 400)) 200" >/dev/null; sleep 0.3
x=$(wfield term geom | cut -d, -f1); y=$(wfield term geom | cut -d, -f2)
# the titlebar 40 px in, across the right edge, then on to the left part
I move $((x + 40)) $((y + 8)) down 1 move $((x + 140)) $((y + 8)) move $((W - 1)) $((y + 8)) move 60 $((y + 8)) move 120 $((y + 8)) up 1
sleep 0.4
check "across the right edge: workspace 2" "$(cur) $(wfield term ws)" "2 2"
nx=$(wfield term geom | cut -d, -f1); fw=$(wfield term geom | cut -d, -f3 | cut -dx -f1)
check "the window came in from the left with the pointer" "$([ "$nx" -ge 0 ] && [ $((nx + fw)) -le "$W" ] && echo yes || echo "no (x=$nx)")" yes
# and back across the left edge
x=$(wfield term geom | cut -d, -f1)
I move $((x + 40)) $((y + 8)) down 1 move $((x + 20)) $((y + 8)) move 0 $((y + 8)) move $((W - 60)) $((y + 8)) move $((W - 360)) $((y + 8)) up 1
sleep 0.4
check "across the left edge: workspace 1" "$(cur) $(wfield term ws)" "1 1"
nx=$(wfield term geom | cut -d, -f1)
check "the window came in from the right" "$([ "$nx" -ge 0 ] && [ $((nx + fw)) -le "$W" ] && echo yes || echo "no (x=$nx)")" yes
kill $C 2>/dev/null
$H stop >/dev/null 2>&1; sleep 0.5
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer' $FBWL_RUN/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all warp tests passed"
exit $fail
