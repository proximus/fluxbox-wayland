#!/bin/sh
# restart.sh - Restart (and SIGHUP) restart fluxbox-wayland inside the
# running compositor: init, the style, keys, menus and rootCommand are read
# again, and every window keeps its place, size, workspace, tabs and state
# (Wayland and X11, maximized, minimized, on another workspace). A
# workspace that is gone sends its windows to the last one. Restart with
# another program still execs it.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
# id, workspace, minimized, maximized, tabs, geometry, app, title of each window
state() { $H remote _windows | awk -F'\t' '{print $2, $4, $5, $8, $10, $13, $14}' | sort | tr '\n' ';'; }
CFG=/tmp/fbwl-restarttest
rm -rf $CFG; mkdir -p $CFG/pics
P1=$CFG/pics/one.png
echo iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg== | base64 -d > $P1
cp $P1 $CFG/pics/two.png
printf '[begin] (Test)\n[end]\n' > $CFG/menu
init() {
    printf 'session.menuFile: %s/menu\nsession.keyFile: %s/keys\nsession.screen0.workspaces: %s\n' $CFG $CFG "$1" > $CFG/init
    printf 'session.screen0.workspaceNames: %s\n' "$2" >> $CFG/init
    printf 'session.screen0.rootCommand: fbsetbg -r %s/pics\n' $CFG >> $CFG/init
}
init 4 "one,two,three,four,"
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5
. /tmp/fbwl-headless.env
X=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' /tmp/fbwl-headless.log | head -1)
PID=$(pgrep -f '/fluxbox-wayland -d' | head -1)

# Wayland windows: one moved (with an X11 window as a tab, if X11 runs), one
# maximized, one minimized, one on workspace 3
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 & C1=$!
sleep 0.6; $H remote "MacroCmd {MoveTo 100 120} {ResizeTo 300 200}" >/dev/null
CLIENTS="$C1"
if DISPLAY=$X timeout 10 sh -c 'xdpyinfo >/dev/null 2>&1 || xwininfo -root >/dev/null 2>&1'; then
    DISPLAY=$X ./$B/tests/x11-icon 120 fbwl-restart > /dev/null & XP=$!
    sleep 1.5 # the new X11 window has the focus: the Wayland one becomes its tab
    $H remote "Attach (title=csd|fbwl-restart)" >/dev/null
    CLIENTS="$CLIENTS $XP"
fi
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 & C2=$!
sleep 0.6; $H remote Maximize >/dev/null
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 & C3=$!
sleep 0.6; $H remote Minimize >/dev/null
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 & C4=$!
sleep 0.6; $H remote "SendToWorkspace 3" >/dev/null
CLIENTS="$CLIENTS $C2 $C3 $C4"
sleep 0.5
BEFORE=$(state)
check "four windows (one with two tabs, if X11 runs)" "$($H remote _windows | wc -l | tr -d ' ')" 4
PICKS=$(grep -c 'background: random from' /tmp/fbwl-headless.log)

# the configuration changes, then Restart
init 4 "eins,zwei,drei,vier,"
$H remote Restart >/dev/null; sleep 1.2
check "the same compositor process" "$(pgrep -f '/fluxbox-wayland -d' | head -1)" "$PID"
alive=0; for p in $CLIENTS; do kill -0 $p 2>/dev/null && alive=$((alive + 1)); done
check "the applications keep running" "$alive" "$(echo $CLIENTS | wc -w | tr -d ' ')"
check "every window as it was" "$(state)" "$BEFORE"
check "init read again (workspace names)" "$($H remote _workspace | sed -n 2p | cut -f2)" eins
check "rootCommand run again" "$(grep -c 'background: random from' /tmp/fbwl-headless.log)" "$((PICKS + 1))"
check "logged" "$(grep -c 'restart: done, 4 windows kept' /tmp/fbwl-headless.log)" 1

# SIGHUP restarts the same way
kill -HUP $PID; sleep 1.2
check "SIGHUP: still running" "$($H remote _ping)" pong
check "SIGHUP: every window as it was" "$(state)" "$BEFORE"

# Restart startfluxbox (the X11 menus of Debian and Ubuntu): the same
$H remote "Restart startfluxbox" >/dev/null; sleep 1.2
check "Restart startfluxbox: every window as it was" "$(state)" "$BEFORE"

# fewer workspaces: the window of workspace 3 goes to the last one (2)
init 2 "eins,zwei,"
$H remote Restart >/dev/null; sleep 1.2
check "two workspaces now" "$($H remote _workspace | head -1 | tr '\t' '\n' | sed -n 's/^count=//p')" 2
check "the window of workspace 3 on workspace 2" "$($H remote _windows | grep -c 'ws=2')" 1
check "none on a workspace that is gone" "$($H remote _windows | grep -c -E 'ws=[34]')" 0

# Restart with another program execs it: the compositor ends
$H remote "Restart true" >/dev/null; sleep 1.5
running=no
for p in $(pgrep -f '/fluxbox-wayland -d'); do
    [ "$(ps -o stat= -p $p 2>/dev/null | cut -c1)" = Z ] || running=yes
done
check "Restart <program>: the compositor is replaced" "$running" no
check "no crash" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer|runtime error' /tmp/fbwl-headless.log)" 0
kill $CLIENTS 2>/dev/null
$H stop >/dev/null 2>&1
[ $fail -eq 0 ] && echo "all restart tests passed"
exit $fail
