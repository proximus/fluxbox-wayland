#!/bin/sh
# interactive2.sh - tabs, move geometry, MRU alt-tab, window menu, resize.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
W() { echo "--- $1"; $H remote _windows | awk -F'\t' '{print $1, $3, $8, $10, $11, $14}'; }

$H start >/dev/null
sleep 0.5
$H run "foot -T one"; sleep 1.2
$H run "foot -T two"; sleep 1.2
$H run "foot -T three"; sleep 1.2
W "three windows"

I drag 300 10 400 110; sleep 0.3
W "drag window 'one' titlebar by +100,+100 (focused window moves)"

# MRU alt-tab: hold Mod1, Tab twice, release -> third most recent
I keydown Mod1+Tab keyup Tab sleep 50 key Mod1+Tab; sleep 0.3
W "Mod1+Tab twice while holding"

# resize with Mod1 + right drag from near bottom-right corner of focused window
$H remote "Focus" >/dev/null
W "before resize"

# tabbing: control+drag titlebar of 'three' (top right) onto window 'one'
I move 900 10 keydown Control+Control_L drag 900 10 400 300 keyup Control+Control_L; sleep 0.4
W "control-drag 'three' onto 'one' -> one window with 2 tabs"
$H shot $FBWL_RUN/fbwl-t1.png
I key Mod4+Tab; sleep 0.3
W "Mod4+Tab -> next tab"
# drag the tab out onto the desktop -> detach (control + drag on the tab)
I keydown Control+Control_L drag 700 110 200 600 keyup Control+Control_L; sleep 0.4
W "control-drag tab to desktop -> detached"
