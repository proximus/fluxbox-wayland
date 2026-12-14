#!/bin/sh
# lifecycle.sh - reconfigure, restyle, restart and exit with windows open.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
$H start >/dev/null; sleep 0.8
$H run "foot -T one"; sleep 1.5
$H run "foot -T two"; sleep 1.5
$H remote Reconfigure; sleep 0.8
$H remote "SetStyle $PWD/data/styles/bloe" ; sleep 0.8
$H remote _windows | wc -l
$H remote RootMenu; sleep 0.3
$H remote Reconfigure; sleep 0.8   # menus are rebuilt while one is open
$H remote _menu
$H remote "MacroCmd {Maximize} {Shade} {Stick} {Minimize}"; sleep 0.3
$H remote "Deiconify all"; sleep 0.3
$H remote "SendToWorkspace 3"; $H remote "Workspace 3"; sleep 0.3
$H remote "ShowDesktop"; $H remote "ShowDesktop"; sleep 0.3
$H remote "ArrangeWindows"; sleep 0.3
$H remote "ToggleDecor"; $H remote "ToggleDecor"; sleep 0.3
$H remote "ToggleToolbarVisible"; $H remote "ToggleToolbarVisible"; sleep 0.3
$H remote "AddWorkspace"; $H remote "RemoveLastWorkspace"; sleep 0.3
$H remote "Delay {Exec true} 100000"; sleep 0.3
$H remote "NoSuchCommand"
I key Mod1+F4; sleep 0.5
$H remote _windows | wc -l
I key Control+Mod1+Delete; sleep 1.5
pgrep -f "/fluxbox-wayland -d" >/dev/null && echo "STILL RUNNING after Exit" || echo "exited cleanly"
grep -cE "AddressSanitizer|runtime error|LeakSanitizer" /tmp/fbwl-headless.log
grep -E -A12 "AddressSanitizer|runtime error" /tmp/fbwl-headless.log | head -40
