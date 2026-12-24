#!/bin/sh
# dnd.sh - drag and drop within a window whose drag icon is under the
# pointer (as Firefox moves its tabs): the drag and its drop go to the
# window, not to the drag icon (counted, Firefox' tabs popped out as
# windows and Firefox waited for the drop forever); the drag ends.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
CFG=/tmp/fbwl-dndtest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\n' $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5
. /tmp/fbwl-headless.env
# a pointer for the whole test (the client asks for it at its start)
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input move 10 10 wait 600000 >/dev/null 2>&1 & KB=$!
sleep 0.3
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/dnd-client 15 > $CFG/out 2>&1 & D=$!
sleep 0.6; $H remote "MoveTo 200 150" >/dev/null; sleep 0.3
# press on the window, drag a little within it, let go there
I move 300 260 down 1 move 310 265 move 330 270 move 360 280 wait 300 up 1
sleep 1
check "the drag started" "$(grep -c '^drag started' $CFG/out)" 1
check "it enters the window, not its own drag icon" "$(grep '^enter' $CFG/out | sort -u | tr '\n' ' ')" "enter main "
check "dropped on the window" "$(grep -c '^drop$' $CFG/out)" 1
check "the drag ends (finished)" "$(grep -c '^finished' $CFG/out)" 1
check "the window still answers" "$($H remote _ping)" pong
kill $D $KB 2>/dev/null
$H stop >/dev/null 2>&1; sleep 0.5
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer' /tmp/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all dnd tests passed"
exit $fail
