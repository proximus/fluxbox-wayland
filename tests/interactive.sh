#!/bin/sh
# interactive.sh - scripted interaction test using virtual input devices.
# Uses the user's ~/.fluxbox configuration. Prints window state after steps.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
W() { echo "--- $1"; $H remote _windows | cut -f1-9,12; }
WS() { $H remote _workspace | head -1; }

. tests/lib/wait.sh
. tests/lib/fbwl.sh
windows() { $H remote _windows | grep -c .; }
# gap: longer than session.doubleClickInterval (250 ms) after a click of
# the same button, so the next press is not taken for a double click
gap() { sleep 0.3; }
# input is done when fbwl-input returns (it waits for the compositor)
$H start >/dev/null
$H run foot; wait_for 1 windows >/dev/null
$H run foot; wait_for 2 windows >/dev/null; drawn
W "two windows"

I move 300 300 click 1
W "clicked first window -> focused"

gap; I drag 300 10 500 200
W "dragged titlebar of first window by (200,190)"

I key Mod1+Tab
W "Mod1+Tab -> other window focused"

I key Control+F2
WS
W "Control+F2 -> workspace 2, nothing visible"
I key Control+F1
WS

gap; I move 900 187 dclick 1
W "double click titlebar of window 1 -> shaded"
gap; I dclick 1
W "double click again -> unshaded"

I key Mod1+F10; drawn
W "Mod1+F10 -> maximized"
I key Mod1+F10; drawn
W "Mod1+F10 -> restored"

I move 1100 100 scroll 1
WS
I scroll -1
WS

I key Control+Mod1+Right
WS
I key Control+Mod1+Left
WS
gap; I move 1059 709 click 1
echo "after clicking toolbar nextwindow arrow"; W ""
gap; I move 180 709 click 1
WS

I move 1100 100 click 3
$H remote _menu
I key Down key Down key Escape
$H remote _menu

I key Mod1+F9
W "Mod1+F9 -> minimized focused"
$H shot $FBWL_RUN/fbwl-int.png
grep -E "ERROR|assert|Segmentation" $FBWL_RUN/fbwl-headless.log | head -5
