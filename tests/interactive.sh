#!/bin/sh
# interactive.sh - scripted interaction test using virtual input devices.
# Uses the user's ~/.fluxbox configuration. Prints window state after steps.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
W() { echo "--- $1"; $H remote _windows | cut -f1-9,12; }
WS() { $H remote _workspace | head -1; }

$H start >/dev/null
sleep 0.5
$H run foot; sleep 1.2
$H run foot; sleep 1.2
W "two windows"

I move 300 300 click 1; sleep 0.3
W "clicked first window -> focused"

I drag 300 10 500 200; sleep 0.3
W "dragged titlebar of first window by (200,190)"

I key Mod1+Tab; sleep 0.3
W "Mod1+Tab -> other window focused"

I key Control+F2; sleep 0.3
WS
W "Control+F2 -> workspace 2, nothing visible"
I key Control+F1; sleep 0.3
WS

I move 900 187 dclick 1; sleep 0.3
W "double click titlebar of window 1 -> shaded"
I dclick 1; sleep 0.3
W "double click again -> unshaded"

I key Mod1+F10; sleep 0.5
W "Mod1+F10 -> maximized"
I key Mod1+F10; sleep 0.5
W "Mod1+F10 -> restored"

I move 1100 100 scroll 1; sleep 0.3
WS
I scroll -1; sleep 0.3
WS

I key Control+Mod1+Right; sleep 0.3
WS
I key Control+Mod1+Left; sleep 0.3
WS
I move 1059 709 click 1; sleep 0.3
echo "after clicking toolbar nextwindow arrow"; W ""
I move 180 709 click 1; sleep 0.3
WS

I move 1100 100 click 3; sleep 0.4
$H remote _menu
I key Down key Down key Escape; sleep 0.3
$H remote _menu

I key Mod1+F9; sleep 0.3
W "Mod1+F9 -> minimized focused"
$H shot /tmp/fbwl-int.png
grep -E "ERROR|assert|Segmentation" /tmp/fbwl-headless.log | head -5
