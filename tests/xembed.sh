#!/bin/sh
# xembed.sh - X11 programs' tray icons (#20): fluxbox-wayland-xembed owns the
# X11 tray (XEmbed, _NET_SYSTEM_TRAY_S0) when XWayland is ready and offers
# each docked icon as a StatusNotifierItem in the toolbar's tray: its
# picture (and its changes), clicks and the wheel go to the program; its
# container window is not shown; the icon goes away when the program
# quits; the X11 tray is left to another program that has it. A private
# session bus (dbus-run-session).
if [ -z "${FBWL_PRIVATE_BUS:-}" ]; then
    command -v dbus-run-session >/dev/null || { echo "skip dbus-run-session missing"; exit 0; }
    exec env FBWL_PRIVATE_BUS=1 dbus-run-session -- sh "$0" "$@"
fi
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
# a pixel of the screen, "RRGGBB" (grim's ppm: the last three bytes)
pixel() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY grim -t ppm -g "$1,$2 1x1" - 2>/dev/null | tail -c 3 | od -An -tx1 | tr -d ' \n'; }
item() { $H remote _trayicons | awk -F'\t' -v id="$1" '$3==id { print $2 }'; }
CFG=/tmp/fbwl-xembedtest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.screen0.toolbar.tools: iconbar, systemtray, clock\n' $CFG > $CFG/init
TRAY=1 FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 1
X=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' /tmp/fbwl-headless.log | head -1)
if [ -z "$X" ] || ! DISPLAY=$X timeout 10 xwininfo -root >/dev/null 2>&1; then
    echo "skip XWayland not usable here"; $H stop >/dev/null 2>&1; exit 0
fi
for i in $(seq 1 30); do grep -q "the X11 tray (_NET_SYSTEM_TRAY_S0) is ours" /tmp/fbwl-headless.log && break; sleep 0.2; done
check "fluxbox-wayland-xembed owns the X11 tray" "$(grep -c 'the X11 tray (_NET_SYSTEM_TRAY_S0) is ours' /tmp/fbwl-headless.log)" 1

DISPLAY=$X ./$B/tests/x11-trayicon 30 testtray > $CFG/icon.log 2>&1 & P=$!
for i in $(seq 1 30); do [ -n "$(item testtray)" ] && break; sleep 0.2; done
G=$(item testtray)
check "the X11 icon is in the tray" "$([ -n "$G" ] && echo yes)" yes
GX=$(echo "$G" | cut -d, -f1); GY=$(echo "$G" | cut -d, -f2); GW=$(echo "$G" | cut -d, -f3 | cut -dx -f1)
CX=$((GX + GW / 2)); CY=$((GY + GW / 2))
sleep 0.5
check "its picture: red" "$(pixel $CX $CY)" ff0000
check "its container is not shown (top left: no red)" "$([ "$(pixel 4 4)" != ff0000 ] && echo yes)" yes
kill -USR1 $P; sleep 0.8
check "it changes: green in the tray" "$(pixel $CX $CY)" 00ff00
I move $CX $CY click 1; sleep 0.5
check "a left click: button 1 for the program" "$(grep -c '^button 1$' $CFG/icon.log)" 1
I click 3; sleep 0.5
check "a right click: button 3" "$(grep -c '^button 3$' $CFG/icon.log)" 1
I scroll -1; sleep 0.5
check "the wheel up: button 4" "$(grep -c '^button 4$' $CFG/icon.log)" 1
kill $P; wait $P 2>/dev/null; sleep 0.8
check "the program quits: its icon is gone" "$(item testtray)" ""
$H stop >/dev/null 2>&1

# another program has the X11 tray: fluxbox-wayland-xembed leaves it
FBWL_XEMBED=0 TRAY=1 FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 1
X=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' /tmp/fbwl-headless.log | head -1)
DISPLAY=$X ./$B/tests/x11-trayicon 10 owner > $CFG/owner.log 2>&1 & O=$!
sleep 0.5
DISPLAY=$X timeout 5 ./$B/fluxbox-wayland-xembed > $CFG/helper.log 2>&1; RC=$?
check "another tray owner: it leaves it (and ends at once, 0)" "$(grep -c "another program's already" $CFG/helper.log) $RC" "1 0"
kill $O 2>/dev/null; wait $O 2>/dev/null
$H stop >/dev/null 2>&1

[ $fail = 0 ] && echo "all xembed tests passed"
exit $fail
