#!/bin/sh
# multihead.sh - two monitors (#3): side by side; the toolbar on the one
# toolbar.onhead says, moved by the toolbar menu's On Head; maximize and
# fullscreen fill one monitor; SendToNextHead/SendToPrevHead/SetHead; the
# apps file's [Head]; Keep Head (focusSameHead): when the focused window
# goes, the focus stays on the monitor with the pointer; the slit's On Head;
# fbsetbg -r in rootCommand: each monitor its own picture.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
outputs() { $H remote _outputs | grep -c .; }
windows() { $H remote _windows | grep -c .; }
# a field of monitor N (1 the first line)
ofield() { $H remote _outputs | sed -n "${1}p" | tr '\t' '\n' | sed -n "s/^$2=//p"; }
obox() { $H remote _outputs | sed -n "${1}p" | cut -f2; }
# a field of the window with that title
wfield() { $H remote _windows | awk -F'\t' -v t="title=$1" -v f="$2" '{ok=0; v=""; for (i=1;i<=NF;i++) { if ($i==t) ok=1; if (index($i,f"=")==1) v=substr($i,length(f)+2) } if (ok) print v}'; }
# the monitor (1, 2) a box x,y,WxH starts on
on() { echo "$1" | awk -F'[,x]' -v x2="$X2" '{print ($1 >= x2) ? 2 : 1}'; }
tb() { $H remote _toolbar | tr '\t' '\n' | sed -n "s/^$1=//p"; }
tbhead() { on "$(tb geom)"; }
item() { $H remote "_menuitem $1"; }
has_item() { [ "$(item "$1")" != none ]; }
# the pointer to a menu item (its submenu opens), or a click on it
to_item() { wait_until has_item "$1"; I move $(item "$1"); }
click_item() { to_item "$1"; I click 1; }
setting() { sed -n "s/^session.screen0.$1:[[:space:]]*//p" $CFG/init; }

CFG=$FBWL_RUN/fbwl-multiheadtest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n  [config] (Configuration)\n[end]\n' > $CFG/menu
: > $CFG/keys
printf '[app] (title=onhead2)\n  [Head] {2}\n[end]\n' > $CFG/apps
printf 'session.menuFile: %s/menu\nsession.keyFile: %s/keys\nsession.appsFile: %s/apps\n' $CFG $CFG $CFG > $CFG/init
# two pictures (1x1) to pick from
mkdir -p $CFG/pics
for p in one two; do
    echo iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg== | base64 -d > $CFG/pics/$p.png
done
printf 'session.screen0.rootCommand: fbsetbg -a -r %s/pics\n' $CFG >> $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
. $FBWL_RUN/fbwl-headless.env

$H remote _headless add 1280x720 >/dev/null
check "a second monitor" "$(wait_for 2 outputs)" 2
W1=$(obox 1 | cut -d, -f3 | cut -dx -f1)
X2=$(obox 2 | cut -d, -f1)
# fbwl-input: layout coordinates over both (wl_output gives no position)
export FBWL_INPUT_EXTENT=$((X2 + $(obox 2 | cut -d, -f3 | cut -dx -f1)))x720
# the picture each monitor shows (the log says it when it picks)
shows() { sed -n "s|.*background: $1 shows $CFG/pics/||p" $FBWL_RUN/fbwl-headless.log | tail -1; }
N1=$($H remote _outputs | sed -n 1p | cut -f1); N2=$($H remote _outputs | sed -n 2p | cut -f1)
wait_until shows "$N2" >/dev/null
check "fbsetbg -r: each monitor its own picture" "$([ -n "$(shows "$N1")" ] && [ "$(shows "$N1")" != "$(shows "$N2")" ] && echo yes)" yes
check "side by side: the second right of the first" "$X2,$(obox 2 | cut -d, -f2)" "$W1,0"

# the toolbar: on the first, toolbar.onhead 2 moves it; the toolbar menu's
# On Head brings it back
check "the toolbar on the first monitor" "$(tbhead)" 1
$H remote "SetResourceValue session.screen0.toolbar.onhead 2" >/dev/null
reconfigure
check "toolbar.onhead 2: on the second" "$(wait_for 2 tbhead)" 2
G=$(tb geom); TX=$(echo "$G" | cut -d, -f1); TY=$(echo "$G" | cut -d, -f2); TW=$(echo "$G" | cut -d, -f3 | cut -dx -f1)
I move $((TX + TW / 2)) $((TY + 8)) click 3
check "the toolbar menu" "$(wait_for open $H remote _menu)" open
to_item "On Head"
check "its On Head lists both monitors" "$(wait_until has_item 'Head 2'; item 'Head 2' | grep -c -v none)" 1
reloaded click_item "Head 1"
check "On Head > Head 1: on the first again" "$(wait_for 1 tbhead)" 1
check "and saved" "$(setting toolbar.onhead)" 1
$H remote HideMenus >/dev/null

# windows: maximize and fullscreen fill their monitor; the head commands
WAYLAND_DISPLAY=$WAYLAND_DISPLAY CSD_TITLE=A ./$B/tests/csd-client 120 0 & CA=$!
wait_for A focused_title >/dev/null; drawn
$H remote "MacroCmd {SetHead 1} {Maximize}" >/dev/null; drawn
check "maximized on the first: its usable area" "$(wait_for "$(ofield 1 usable)" wfield A geom)" "$(ofield 1 usable)"
$H remote SendToNextHead >/dev/null; drawn
check "SendToNextHead: maximized on the second" "$(wait_for "$(ofield 2 usable)" wfield A geom)" "$(ofield 2 usable)"
$H remote SendToPrevHead >/dev/null; drawn
check "SendToPrevHead: back on the first" "$(wait_for "$(ofield 1 usable)" wfield A geom)" "$(ofield 1 usable)"
$H remote "MacroCmd {Maximize} {SetHead 2} {Fullscreen}" >/dev/null; drawn
check "SetHead 2, fullscreen: the whole second monitor" "$(wait_for "$(obox 2)" wfield A geom)" "$(obox 2)"
$H remote "MacroCmd {Fullscreen} {SetHead 1}" >/dev/null; drawn
check "SetHead 1: on the first" "$(on "$(wfield A geom)")" 1

# the apps file: [Head] {2}
WAYLAND_DISPLAY=$WAYLAND_DISPLAY CSD_TITLE=onhead2 ./$B/tests/csd-client 120 0 & CH=$!
wait_for onhead2 focused_title >/dev/null; drawn
check "[Head] {2}: it opens on the second" "$(on "$(wfield onhead2 geom)")" 2

# Keep Head: A on the first, onhead2 on the second, then C on the first
# (focused); the pointer on the first. Without it the focus goes back to the
# window focused before (onhead2), with it to the one on the pointer's
# monitor (A)
I move 100 100
WAYLAND_DISPLAY=$WAYLAND_DISPLAY CSD_TITLE=C ./$B/tests/csd-client 120 0 & CC=$!
wait_for C focused_title >/dev/null; drawn
check "C on the first" "$(on "$(wfield C geom)")" 1
kill $CC; wait $CC 2>/dev/null
check "C gone: the window focused before it, on the other monitor" "$(wait_for onhead2 focused_title)" onhead2
$H remote "SetResourceValue session.screen0.focusSameHead true" >/dev/null
reconfigure
WAYLAND_DISPLAY=$WAYLAND_DISPLAY CSD_TITLE=C ./$B/tests/csd-client 120 0 & CC=$!
wait_for C focused_title >/dev/null; drawn
kill $CC; wait $CC 2>/dev/null
check "Keep Head: C gone, the focus stays on the pointer's monitor" "$(wait_for A focused_title)" A
check "Keep Head in Focus Model" "$($H remote _menutree | grep -c '^    Keep Head$')" 1

# the slit and the toolbar in Configuration: an On Head each, both monitors
check "On Head in Configuration > Slit and > Toolbar" "$($H remote _menutree | grep -A2 '^    On Head/$' | grep -c '^      Head [12]$')" 4
check "the slit menu has it" "$($H remote _menutree | awk '/^  Slit\/$/ {s=1; next} /^  [^ ]/ {s=0} s && /^    On Head\/$/ {n++} END {print n+0}')" 1

kill $CA $CH 2>/dev/null; wait $CA $CH 2>/dev/null
stopped
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer' $FBWL_RUN/fbwl-headless.log)" 0
exit $fail
