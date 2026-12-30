#!/bin/sh
# lifecycle.sh - reconfigure, restyle, restart and exit with windows open.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
tb_visible() { $H remote _toolbar | cut -f1; }
focused_title() { $H remote _windows | awk -F'\t' '$3=="focused=1" { for (i=1;i<=NF;i++) if (index($i,"title=")==1) print substr($i,7) }'; }
windows() { $H remote _windows | wc -l; }
$H start >/dev/null
wait_for visible=1 tb_visible >/dev/null
$H run "foot -T one"; wait_for one focused_title >/dev/null
$H run "foot -T two"; wait_for two focused_title >/dev/null
reloaded $H remote Reconfigure
reloaded $H remote "SetStyle $PWD/data/styles/bloe"
$H remote _windows | wc -l
$H remote RootMenu; wait_for open $H remote _menu >/dev/null
reloaded $H remote Reconfigure   # menus are rebuilt while one is open
$H remote _menu
# commands one after the other, each done when the remote command returns
$H remote "MacroCmd {Maximize} {Shade} {Stick} {Minimize}"
$H remote "Deiconify all"
$H remote "SendToWorkspace 3"; $H remote "Workspace 3"
$H remote "ShowDesktop"; $H remote "ShowDesktop"
$H remote "ArrangeWindows"
$H remote "ToggleDecor"; $H remote "ToggleDecor"
$H remote "ToggleToolbarVisible"; $H remote "ToggleToolbarVisible"
$H remote "AddWorkspace"; $H remote "RemoveLastWorkspace"
$H remote "Delay {Exec true} 100000"
$H remote "NoSuchCommand"
# signals: USR1/USR2 reconfigure, HUP restarts in place (the windows stay).
# They must not kill the compositor, whichever thread the kernel delivers
# them to.
P=$(pgrep -f "/fluxbox-wayland -d" | head -1)
NWIN=$(windows)
for sig in USR1 USR2 HUP; do
    reloaded kill -$sig "$P"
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
reloaded $H remote "Restart /usr/bin/startfluxbox"
if kill -0 "$P" 2>/dev/null && $H remote _ping >/dev/null 2>&1 && \
   [ "$(tr '\0' ' ' < /proc/$P/cmdline | grep -c fluxbox-wayland)" -eq 1 ]; then
    echo "ok   Restart startfluxbox restarts fluxbox-wayland"
else
    echo "FAIL Restart startfluxbox did not restart fluxbox-wayland"
fi
[ "$(windows)" -eq "$NWIN" ] && echo "ok   the windows survive SIGHUP and Restart" ||
    echo "FAIL the windows did not survive SIGHUP and Restart"
$H run "foot -T three"; wait_for three focused_title >/dev/null
I key Mod1+F4
wait_for "$NWIN" windows
# exited: no process left that is not a zombie (a zombie, not reaped yet by
# PID 1 of a CI container, has exited)
alive() {
    running=0
    for p in $(pgrep -f "/fluxbox-wayland -d"); do
        [ "$(ps -o stat= -p $p 2>/dev/null | cut -c1)" = Z ] || running=1
    done
    echo $running
}
I key Control+Mod1+Delete
[ "$(wait_for 0 alive)" = 1 ] && echo "STILL RUNNING after Exit" || echo "exited cleanly"
grep -E "Assertion|Aborted|Segmentation" /tmp/fbwl-headless.log && echo "SHUTDOWN CRASHED"
grep -cE "AddressSanitizer|runtime error|LeakSanitizer" /tmp/fbwl-headless.log
grep -E -A12 "AddressSanitizer|runtime error" /tmp/fbwl-headless.log | head -40
