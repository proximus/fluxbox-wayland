#!/bin/sh
# dnd.sh - drag and drop within a window whose drag icon is under the
# pointer (as Firefox moves its tabs): the drag and its drop go to the
# window, not to the drag icon (counted, Firefox' tabs popped out as
# windows and Firefox waited for the drop forever); the drag ends. A window
# that makes itself bigger after it is shown stays on the screen.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
pointers() { $H remote _input | grep -c '^pointer'; }
said() { grep -c "^$1" $CFG/out; }
titled() { $H remote _windows | grep -c "title=$1"; }
wfield() { $H remote _windows | awk -F'\t' -v t="title=$1" -v f="$2" '{ok=0; v=""; for (i=1;i<=NF;i++) { if ($i==t) ok=1; if (index($i,f"=")==1) v=substr($i,length(f)+2) } if (ok) print v}'; }
# a window that grows on its own 0.5 s after it is shown: its frame is no
# longer GEOM, and the compositor's answer (a smaller size) is drawn
grown() { [ "$(wfield "$1" geom)" != "$2" ] && [ "$(wfield "$1" configuring)" = 0 ]; }
CFG=$FBWL_RUN/fbwl-dndtest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\n' $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
. $FBWL_RUN/fbwl-headless.env
# a pointer for the whole test (the client asks for it at its start)
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input move 10 10 wait 600000 >/dev/null 2>&1 & KB=$!
wait_for 1 pointers >/dev/null
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/dnd-client 15 > $CFG/out 2>&1 & D=$!
wait_for dnd focused_title >/dev/null; $H remote "MoveTo 200 150" >/dev/null
# press on the window, drag a little within it, let go there
I move 300 260 down 1 move 310 265 move 330 270 move 360 280 wait 300 up 1
# the drop is done when the program says the drag finished
wait_for 1 said finished >/dev/null
check "the drag started" "$(grep -c '^drag started' $CFG/out)" 1
check "it enters the window, not its own drag icon" "$(grep '^enter' $CFG/out | sort -u | tr '\n' ' ')" "enter main "
check "dropped on the window" "$(grep -c '^drop$' $CFG/out)" 1
check "the drag ends (finished)" "$(grep -c '^finished' $CFG/out)" 1
check "the window still answers" "$($H remote _ping)" pong
kill $D 2>/dev/null; wait $D 2>/dev/null

# a window that makes itself bigger after it is shown (Firefox' window for a
# dragged out tab): still on the screen, shrunk to it if larger
W=$($H remote _outputs | head -1 | cut -f2 | cut -d, -f3 | cut -dx -f1)
CSD_TITLE=grow CSD_GROW=700x400 WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 10 0 & G=$!
wait_for grow focused_title >/dev/null; $H remote "MoveTo $((W - 400)) 100" >/dev/null
wait_until grown grow "$(wfield grow geom)"
g=$($H remote _windows | awk -F'\t' '/title=grow/ { for (i=1;i<=NF;i++) if (index($i,"geom=")==1) print substr($i,6) }')
gx=$(echo "$g" | cut -d, -f1); gw=$(echo "$g" | cut -d, -f3 | cut -dx -f1)
check "grown on its own: still all on the screen" "$([ $((gx + gw)) -le "$W" ] && echo yes || echo "no ($g)")" yes
check "at its new size" "$gw" 702
kill $G 2>/dev/null; wait $G 2>/dev/null; wait_for 0 titled grow >/dev/null
CSD_TITLE=huge CSD_GROW=3000x3000 WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 10 0 & G=$!
wait_for huge focused_title >/dev/null; $H remote "MoveTo 50 50" >/dev/null
wait_until grown huge "$(wfield huge geom)"
g=$($H remote _windows | awk -F'\t' '/title=huge/ { for (i=1;i<=NF;i++) if (index($i,"geom=")==1) print substr($i,6) }')
gw=$(echo "$g" | cut -d, -f3 | cut -dx -f1)
check "larger than the screen: shrunk to it" "$([ "$gw" -le "$W" ] && echo yes || echo "no ($g)")" yes
kill $G $KB 2>/dev/null
stopped
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer' $FBWL_RUN/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all dnd tests passed"
exit $fail
