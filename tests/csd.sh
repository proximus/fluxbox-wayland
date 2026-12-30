#!/bin/sh
# csd.sh - a client that draws a margin around its window (the shadow of
# GTK apps and Firefox with client side decorations) and says where its
# window is with xdg_surface.set_window_geometry: the window part must be
# exactly in the frame's client area (it was drawn shifted by the margin a
# second time, over the titlebar, and clicks missed) and the margin must not
# cover the frame.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
windows() { $H remote _windows | grep -c 'app=csd'; }
$H start >/dev/null
. $FBWL_RUN/fbwl-headless.env
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 8 20 & CP=$!
wait_for 1 windows >/dev/null
$H remote "MacroCmd {MoveTo 200 150} {ResizeTo 300 200}" >/dev/null; drawn
L=$($H remote _windows | grep 'app=csd')
G=$(echo "$L" | tr '\t' '\n' | sed -n 's/^geom=//p'); C=$(echo "$L" | tr '\t' '\n' | sed -n 's/^client=//p')
WAYLAND_DISPLAY=$WAYLAND_DISPLAY grim -t ppm $FBWL_RUN/fbwl-csd.ppm
# the client area: frame position + borders/titlebar (frame size - client size,
# the titlebar and handle are at the top and bottom, the borders equal)
python3 - "$G" "$C" $FBWL_RUN/fbwl-csd.ppm <<'PY' > $FBWL_RUN/fbwl-csd.out
import sys
g, c, f = sys.argv[1], sys.argv[2], sys.argv[3]
fx, fy, fwh = g.split(','); fw, fh = map(int, fwh.split('x')); fx, fy = int(fx), int(fy)
cw, ch = map(int, c.split('x'))
data = open(f, 'rb').read()
parts = data.split(maxsplit=4)
W, H = int(parts[1]), int(parts[2]); px = parts[4]
def at(x, y):
    i = (y * W + x) * 3
    r, g, b = px[i], px[i + 1], px[i + 2]
    return 'green' if g > 200 and r < 50 else 'red' if r > 200 and g < 50 else 'other'
b = (fw - cw) // 2
# find the client area's top: the first green row in the middle column
mid = fx + fw // 2
top = next((y for y in range(fy, fy + fh) if at(mid, y) == 'green'), None)
print('left', at(fx + b, fy + fh // 2), at(fx + b - 1, fy + fh // 2) != 'green')
print('right', at(fx + b + cw - 1, fy + fh // 2), at(fx + b + cw, fy + fh // 2) != 'green')
print('top', top is not None and at(mid, top + ch - 1) == 'green' and at(mid, top + ch) != 'green')
print('red', sum(at(x, y) == 'red' for x in range(fx, fx + fw) for y in range(fy, fy + fh)))
PY
check "client area starts at the left border" "$(sed -n 's/^left //p' $FBWL_RUN/fbwl-csd.out)" "green True"
check "and ends at the right border" "$(sed -n 's/^right //p' $FBWL_RUN/fbwl-csd.out)" "green True"
check "it is exactly as high as the client size" "$(sed -n 's/^top //p' $FBWL_RUN/fbwl-csd.out)" True
check "none of the margin is drawn over the frame" "$(sed -n 's/^red //p' $FBWL_RUN/fbwl-csd.out)" 0
# without decorations the client's margin (its shadow) is shown again
$H remote "SetDecor NONE" >/dev/null; drawn
L=$($H remote _windows | grep 'app=csd'); G=$(echo "$L" | tr '\t' '\n' | sed -n 's/^geom=//p')
WAYLAND_DISPLAY=$WAYLAND_DISPLAY grim -t ppm $FBWL_RUN/fbwl-csd.ppm
python3 - "$G" $FBWL_RUN/fbwl-csd.ppm <<'PY' > $FBWL_RUN/fbwl-csd.out
import sys
g, f = sys.argv[1], sys.argv[2]
fx, fy, fwh = g.split(','); fx, fy = int(fx), int(fy)
data = open(f, 'rb').read(); parts = data.split(maxsplit=4)
W = int(parts[1]); px = parts[4]
def at(x, y):
    i = (y * W + x) * 3
    return 'green' if px[i + 1] > 200 and px[i] < 50 else 'red' if px[i] > 200 and px[i + 1] < 50 else 'other'
print(at(fx, fy), at(fx - 5, fy - 5))
PY
check "undecorated: window at the frame position, its own margin around it" "$(cat $FBWL_RUN/fbwl-csd.out)" "green red"
kill $CP 2>/dev/null; wait $CP 2>/dev/null; wait_for 0 windows >/dev/null

# Firefox keeps a surface at -200,-200 outside its window and its drawing
# waits for that surface's frame callbacks (it froze on NVIDIA): it must
# get them although it is cut off by the frame and off screen.
$H remote "SetDecor NORMAL" >/dev/null 2>&1
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 3 20 helper > $FBWL_RUN/fbwl-csd-helper.out & HP=$!
wait_for 1 windows >/dev/null
$H remote "MoveTo 0 0" >/dev/null; wait $HP
N=$(sed -n 's/^helper frames: //p' $FBWL_RUN/fbwl-csd-helper.out)
check "a hidden helper surface still gets frame callbacks (got ${N:-0} in 3 s)" \
      "$([ "${N:-0}" -ge 30 ] && echo yes || echo no)" yes
# a surface without a role (Firefox draws a restored window's content into
# one before it gives it a role, and waited for it): frame callbacks too
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 3 20 roleless > $FBWL_RUN/fbwl-csd-roleless.out & RP=$!
wait $RP
N=$(sed -n 's/^roleless frames: //p' $FBWL_RUN/fbwl-csd-roleless.out)
check "a surface without a role gets frame callbacks (got ${N:-0} in 3 s)" \
      "$([ "${N:-0}" -ge 30 ] && echo yes || echo no)" yes
$H stop
exit $fail
