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
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
# a pixel of the screen, "RRGGBB" (grim's ppm: the last three bytes)
pixel() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY grim -t ppm -g "$1,$2 1x1" - 2>/dev/null | tail -c 3 | od -An -tx1 | tr -d ' \n'; }
item() { $H remote _trayicons | awk -F'\t' -v id="$1" '$3==id { print $2 }'; }
. tests/lib/wait.sh
logged() { grep -c "$1" $FBWL_RUN/fbwl-headless.log; }
has_item() { [ -n "$(item "$1")" ]; }
# what the program got (it logs each button)
got() { grep -c "^$1\$" $CFG/icon.log; }
CFG=$FBWL_RUN/fbwl-xembedtest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.screen0.toolbar.tools: iconbar, systemtray, clock\n' $CFG > $CFG/init
TRAY=1 FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
X=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' $FBWL_RUN/fbwl-headless.log | head -1)
if [ -z "$X" ] || ! DISPLAY=$X timeout 10 xwininfo -root >/dev/null 2>&1; then
    echo "skip XWayland not usable here"; $H stop >/dev/null 2>&1; exit 0
fi
check "fluxbox-wayland-xembed owns the X11 tray" "$(WAIT_FOR=6 wait_for 1 logged 'the X11 tray (_NET_SYSTEM_TRAY_S0) is ours')" 1

DISPLAY=$X ./$B/tests/x11-trayicon 30 testtray > $CFG/icon.log 2>&1 & P=$!
WAIT_FOR=6 wait_until has_item testtray
G=$(item testtray)
check "the X11 icon is in the tray" "$([ -n "$G" ] && echo yes)" yes
GX=$(echo "$G" | cut -d, -f1); GY=$(echo "$G" | cut -d, -f2); GW=$(echo "$G" | cut -d, -f3 | cut -dx -f1)
CX=$((GX + GW / 2)); CY=$((GY + GW / 2))
check "its picture: red" "$(wait_for ff0000 pixel $CX $CY)" ff0000
check "its container is not shown (top left: no red)" "$([ "$(pixel 4 4)" != ff0000 ] && echo yes)" yes
kill -USR1 $P
check "it changes: green in the tray" "$(wait_for 00ff00 pixel $CX $CY)" 00ff00
I move $CX $CY click 1
check "a left click: button 1 for the program" "$(wait_for 1 got 'button 1')" 1
I click 3
check "a right click: button 3" "$(wait_for 1 got 'button 3')" 1
I scroll -1
check "the wheel up: button 4" "$(wait_for 1 got 'button 4')" 1
kill $P; wait $P 2>/dev/null
check "the program quits: its icon is gone" "$(wait_for '' item testtray)" ""
$H stop >/dev/null 2>&1

# another program has the X11 tray: fluxbox-wayland-xembed leaves it
FBWL_XEMBED=0 TRAY=1 FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
X=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' $FBWL_RUN/fbwl-headless.log | head -1)
: > $CFG/owner.log
DISPLAY=$X ./$B/tests/x11-trayicon 10 owner > $CFG/owner.log 2>&1 & O=$!
# it says owner when the X server has made it the owner
owns() { grep -c '^owner$' $CFG/owner.log; }
WAIT_FOR=10 wait_for 1 owns >/dev/null
DISPLAY=$X timeout 5 ./$B/fluxbox-wayland-xembed > $CFG/helper.log 2>&1; RC=$?
check "another tray owner: it leaves it (and ends at once, 0)" "$(grep -c "another program's already" $CFG/helper.log) $RC" "1 0"
kill $O 2>/dev/null; wait $O 2>/dev/null
$H stop >/dev/null 2>&1

[ $fail = 0 ] && echo "all xembed tests passed"
exit $fail
