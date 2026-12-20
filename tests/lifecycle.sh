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
# signals: USR1/USR2 reconfigure, HUP restarts in place (the windows stay).
# They must not kill the compositor, whichever thread the kernel delivers
# them to.
P=$(pgrep -f "/fluxbox-wayland -d" | head -1)
NWIN=$($H remote _windows | wc -l)
for sig in USR1 USR2 HUP; do
    kill -$sig "$P"; sleep 1.5
    if kill -0 "$P" 2>/dev/null && $H remote _ping >/dev/null 2>&1; then
        echo "SIG$sig: compositor alive"
    else
        echo "SIG$sig: COMPOSITOR DIED"
    fi
done
# the restarted process must not inherit the variables it exported itself,
# or wlroots would try to run nested inside its own (closed) display
env_leak=$(tr '\0' '\n' < /proc/$P/environ | grep -cE '^(WAYLAND_DISPLAY|DISPLAY|FLUXBOX_SOCKET)=')
[ "$env_leak" -eq 0 ] && echo "restart environment: clean" || echo "RESTART INHERITED ITS OWN DISPLAY VARIABLES"
for t in /proc/$P/task/*; do
    blk=$(sed -n 's/^SigBlk:\t//p' "$t/status")
    # SIGHUP(1) SIGINT(2) SIGUSR1(10) SIGUSR2(12) SIGTERM(15) -> 0x4a03
    [ $(( 0x$blk & 0x4a03 )) -eq $(( 0x4a03 )) ] || echo "thread $(cat $t/comm) does not block the handled signals"
done
# Debian/Ubuntu's menu has "[restart] (FluxBox) {/usr/bin/startfluxbox}":
# it must restart us, not exec the X11 starter (that ended the session)
$H remote "Restart /usr/bin/startfluxbox"; sleep 1.5
if kill -0 "$P" 2>/dev/null && $H remote _ping >/dev/null 2>&1 && \
   [ "$(tr '\0' ' ' < /proc/$P/cmdline | grep -c fluxbox-wayland)" -eq 1 ]; then
    echo "ok   Restart startfluxbox restarts fluxbox-wayland"
else
    echo "FAIL Restart startfluxbox did not restart fluxbox-wayland"
fi
[ "$($H remote _windows | wc -l)" -eq "$NWIN" ] && echo "ok   the windows survive SIGHUP and Restart" ||
    echo "FAIL the windows did not survive SIGHUP and Restart"
$H run "foot -T three"; sleep 1.5
I key Mod1+F4; sleep 0.5
$H remote _windows | wc -l
I key Control+Mod1+Delete; sleep 1.5
# (a zombie, not reaped yet by PID 1 of a CI container, has exited)
running=0
for p in $(pgrep -f "/fluxbox-wayland -d"); do
    [ "$(ps -o stat= -p $p 2>/dev/null | cut -c1)" = Z ] || running=1
done
[ $running = 1 ] && echo "STILL RUNNING after Exit" || echo "exited cleanly"
grep -E "Assertion|Aborted|Segmentation" /tmp/fbwl-headless.log && echo "SHUTDOWN CRASHED"
grep -cE "AddressSanitizer|runtime error|LeakSanitizer" /tmp/fbwl-headless.log
grep -E -A12 "AddressSanitizer|runtime error" /tmp/fbwl-headless.log | head -40
