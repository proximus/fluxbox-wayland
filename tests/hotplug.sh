#!/bin/sh
# hotplug.sh - the only monitor goes away and comes back (unplugged, or a
# DisplayPort monitor that reports itself disconnected while a text console
# has it): the windows stay where they were, maximized ones stay maximized,
# the X11 scale does not change in between. (The windows were "centered" on
# the new monitor while it was still being set up, at 0x0: half outside the
# top left corner.)
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
geoms() { $H remote _windows | awk -F'\t' '{print $13, $5, $10}' | sort | tr '\n' ' '; }
. tests/lib/wait.sh
windows() { $H remote _windows | grep -c .; }
outputs() { $H remote _outputs | grep -c .; }
# how many tabs have not answered every size they were sent: 0, every
# window has drawn at its size (sizes the compositor changed included)
configuring() { $H remote _windows | tr '\t' '\n' | sed -n 's/^configuring=//p' | awk '{ n += $1 } END { print n + 0 }'; }
drawn() { wait_for 0 configuring >/dev/null; }
CFG=/tmp/fbwl-hotplugtest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.keyFile: %s/keys\n' $CFG $CFG > $CFG/init
printf 'session.screen0.scale: 1.25\n' > $CFG/init-wayland
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
. /tmp/fbwl-headless.env
X=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' /tmp/fbwl-headless.log | head -1)
OUT0=$($H remote _outputs)
NAME=$(echo "$OUT0" | cut -f1 | head -1)

# each new window has the focus: the commands are for it
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 60 0 & C1=$!
wait_for 1 windows >/dev/null; $H remote "MacroCmd {MoveTo 300 200} {ResizeTo 400 300}" >/dev/null
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 60 0 & C2=$!
wait_for 2 windows >/dev/null; $H remote "Maximize" >/dev/null
x11=no
if DISPLAY=$X timeout 10 sh -c 'xdpyinfo >/dev/null 2>&1 || xwininfo -root >/dev/null 2>&1'; then
    x11=yes
    DISPLAY=$X ./$B/tests/x11-icon 60 fbwl-hotplug > /dev/null & XP=$!
    wait_for 3 windows >/dev/null; $H remote "MoveTo 700 400" >/dev/null
fi
drawn
BEFORE=$(geoms)
check "a maximized window" "$($H remote _windows | grep -c 'max=1')" 1

$H remote _headless remove "$NAME" >/dev/null
check "the monitor is gone" "$(wait_for 0 outputs)" 0
drawn
check "no monitor: the windows stay" "$(geoms)" "$BEFORE"
check "the compositor still runs" "$($H remote _ping)" pong

# the same monitor again: its size in pixels (layout size x scale)
PX=$(echo "$OUT0" | head -1 | awk -F'\t' '{split($2, g, ","); split(g[3], wh, "x"); sc = substr($3, 7); printf "%dx%d", wh[1] * sc + 0.5, wh[2] * sc + 0.5}')
$H remote _headless add "$PX" >/dev/null; wait_for 1 outputs >/dev/null; drawn
OUT1=$($H remote _outputs)
check "a monitor again, at the same scale" "$(echo "$OUT1" | cut -f3)" "$(echo "$OUT0" | cut -f3)"
check "the windows are where they were" "$(geoms)" "$BEFORE"
check "still maximized" "$($H remote _windows | grep -c 'max=1')" 1

# a second monitor that goes away: its windows come to the first one
$H remote _headless add 1280x720 >/dev/null; wait_for 2 outputs >/dev/null
N2=$($H remote _outputs | cut -f1 | tail -1)
G2=$($H remote _outputs | tail -1 | cut -f2)
X2=$(echo "$G2" | cut -d, -f1)
$H remote "MacroCmd {MoveTo $((X2 + 100)) 100}" >/dev/null
$H remote _headless remove "$N2" >/dev/null; wait_for 1 outputs >/dev/null
W1=$($H remote _outputs | head -1 | cut -f2 | cut -d, -f3 | cut -dx -f1)
off() { $H remote _windows | awk -F'\t' -v w="$W1" '{split(substr($10, 6), g, ","); if (g[1] >= w) n++} END {print n + 0}'; }
check "windows of a removed second monitor come to the first" "$(wait_for 0 off)" 0

kill $C1 $C2 $XP 2>/dev/null
$H stop >/dev/null 2>&1
[ $fail -eq 0 ] && echo "all hotplug tests passed"
exit $fail
