#!/bin/sh
# fullscreen.sh - a fullscreen window covers the toolbar, also for input:
# pointer events at the bottom edge go to the window (e.g. edge panning in
# games), not to the hidden toolbar.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
focused() { $H remote _windows | awk -F'\t' '/focused=1/ {print $1}'; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
# input is done when fbwl-input returns; a frame changes (fullscreen or
# not) when its program has drawn the new size (drawn)
titled() { $H remote _windows | grep -c "title=$1"; }

$H start >/dev/null
$H run "foot -T f0"; wait_for f0 focused_title >/dev/null
$H run "foot -T f1"; wait_for f1 focused_title >/dev/null; drawn
# toolbar row: middle of the bottom of the screen
BOTTOM=$(( $($H remote _outputs | head -1 | sed 's/.*,\([0-9]*\)x\([0-9]*\)\tscale.*/\2/') - 5 ))

# without fullscreen the toolbar takes the wheel (OnToolbar Mouse5 NextWindow)
f=$(focused); I move 640 $BOTTOM scroll 1
check "visible toolbar takes the wheel" "$([ "$(focused)" != "$f" ] && echo switched || echo same)" switched

$H remote "Fullscreen" >/dev/null; drawn
f=$(focused)
check "(fullscreen)" "$($H remote _windows | awk -F'\t' -v id="$f" '$1==id {print $6}')" "full=1"
I move 640 $BOTTOM scroll 1
check "hidden toolbar does not take the wheel" "$(focused)" "$f"
I move 640 $BOTTOM click 3
check "hidden toolbar does not take clicks" "$(focused)/$($H remote _menu)" "$f/closed"
$H remote "Fullscreen" >/dev/null; drawn
f=$(focused); I move 640 $BOTTOM scroll 1
check "after leaving fullscreen the toolbar works again" "$([ "$(focused)" != "$f" ] && echo switched || echo same)" switched

# X11: a window that asks for fullscreen before it maps (SDL games) maps
# fullscreen, above the dock, with no decorations
X=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' $FBWL_RUN/fbwl-headless.log | head -1)
if [ -n "$X" ]; then
    DISPLAY=$X ./${BUILD:-build}/tests/x11-icon 30 x11full fullscreen >/dev/null & XP=$!
    wait_for 1 titled x11full >/dev/null
    OUT=$($H remote _outputs | head -1 | sed 's/^[^\t]*\t\([0-9,x-]*\).*/\1/')
    row=$($H remote _windows | awk -F'\t' '/title=x11full/')
    full=$(echo "$row" | tr '\t' '\n' | grep '^full=')
    layer=$(echo "$row" | tr '\t' '\n' | grep '^layer=')
    geom=$(echo "$row" | tr '\t' '\n' | grep '^geom=' | cut -d= -f2)
    check "X11 fullscreen before map: fullscreen" "$full $layer" "full=1 layer=AboveDock"
    check "X11 fullscreen before map: the whole output" "$geom" "$OUT"
    kill $XP 2>/dev/null; wait $XP 2>/dev/null
else
    echo "skip X11 (no XWayland)"
fi

$H stop
exit $fail
