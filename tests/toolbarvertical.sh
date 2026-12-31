#!/bin/sh
# toolbarvertical.sh - the toolbar at the left and right edge (#10), like
# fluxbox': laid out along the edge and turned (the left one reads upwards,
# the right one downwards), windows kept off it, its iconbar buttons
# clicked where they are, auto hidden off its edge; button.<name> tools
# (toolbar.button.<name>.label and .commands, one per mouse button) and
# spacers (spacer: a share of the room, spacer_N: N pixels).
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
tb() { $H remote _toolbar | tr '\t' '\n' | sed -n "s/^$1=//p"; }
gx() { tb geom | cut -d, -f1; }
gy() { tb geom | cut -d, -f2; }
gw() { tb geom | cut -d, -f3 | cut -dx -f1; }
gh() { tb geom | cut -dx -f2; }
usable() { $H remote _outputs | head -1 | tr '\t' '\n' | sed -n 's/^usable=//p'; }
# a tool's place along the toolbar: x+w
tool() { tb tools | tr ' ' '\n' | sed -n "s/^$1@//p"; }
# the middle of an iconbar button (its box on the screen)
button_mid() { $H remote _iconbar | grep "^$1	" | tr '\t' '\n' | sed -n 's/^box=//p' | awk -F'[,x]' '{printf "%d %d", $1 + $3 / 2, $2 + $4 / 2}'; }
windows() { $H remote _windows | grep -c .; }

CFG=$FBWL_RUN/fbwl-tbverticaltest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n  [config] (Configuration)\n[end]\n' > $CFG/menu
: > $CFG/keys
init() {
    cat > $CFG/init <<EOT
session.menuFile: $CFG/menu
session.keyFile: $CFG/keys
session.screen0.toolbar.placement: $1
session.screen0.toolbar.widthPercent: 80
session.screen0.toolbar.tools: workspacename, button.one, button.none, spacer_30, spacer_0, spacer_x, iconbar, spacer, button.right, clock
session.screen0.toolbar.button.one.label: One
session.screen0.toolbar.button.one.commands: Exec touch $FBWL_RUN/tbv-b1 : : Exec touch $FBWL_RUN/tbv-b3
session.screen0.toolbar.button.none.commands: Exec true
session.screen0.toolbar.button.right.label: Right
session.screen0.toolbar.button.right.commands: Exec touch $FBWL_RUN/tbv-r1::Exec touch $FBWL_RUN/tbv-r2
EOT
}
init LeftCenter
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
. $FBWL_RUN/fbwl-headless.env
OW=$($H remote _outputs | head -1 | cut -f2 | cut -d, -f3 | cut -dx -f1)
OH=$($H remote _outputs | head -1 | cut -f2 | cut -dx -f2)

check "LeftCenter: vertical" "$(tb vertical)" 1
check "at the left edge, as long as 80% of its height, in the middle" \
      "$(gx) $(gh) $(gy)" "0 $((OH * 80 / 100)) $(((OH - OH * 80 / 100) / 2))"
check "narrow: its height is the horizontal one's" "$([ "$(gw)" -lt 40 ] && echo yes)" yes
check "windows are kept off it" "$(usable)" "$(gw),0,$((OW - $(gw)))x$OH"
check "a button needs a label, a spacer a size above 0" \
      "$(tb tools | tr ' ' '\n' | sed 's/@.*//' | tr '\n' ' ')" "workspacename button.one spacer_30 iconbar spacer button.right clock "
check "spacer_30: 30 pixels" "$(tool spacer_30 | cut -d+ -f2)" 30
IW=$(tool iconbar | cut -d+ -f2); SW=$(tool spacer | cut -d+ -f2)
check "spacer: shares the room with the iconbar" "$([ $((IW - SW)) -ge 0 ] && [ $((IW - SW)) -le 1 ] && echo yes)" yes

# the iconbar: a button for each window, clicked where it is
WAYLAND_DISPLAY=$WAYLAND_DISPLAY CSD_TITLE=first ./$B/tests/csd-client 120 0 & C1=$!
wait_for first focused_title >/dev/null
WAYLAND_DISPLAY=$WAYLAND_DISPLAY CSD_TITLE=second ./$B/tests/csd-client 120 0 & C2=$!
wait_for second focused_title >/dev/null; drawn
wait_until test -n "$(button_mid first)"
Y1=$(button_mid first | cut -d' ' -f2); Y2=$(button_mid second | cut -d' ' -f2)
check "the buttons one above the other, the first one lower (it reads upwards)" "$([ "$Y1" -gt "$Y2" ] && echo yes)" yes
I move $(button_mid first) click 1
check "a click on the first one's button focuses it" "$(wait_for first focused_title)" first

# button.one: a command for each mouse button ("a : : b": left a, middle
# none, right b, like fluxbox)
mid() { tool "$1" | awk -F+ -v x="$(gx)" -v y="$(gy)" -v w="$(gw)" -v len="$(gh)" -v edge="$2" \
    '{ a = $1 + $2 / 2; if (edge == "left") printf "%d %d", x + w / 2, y + len - 1 - a; else printf "%d %d", x + w / 2, y + 1 + a }'; }
rm -f $FBWL_RUN/tbv-b1 $FBWL_RUN/tbv-b2 $FBWL_RUN/tbv-b3
I move $(mid button.one left) click 1
check "button.one, the left button: its first command" "$(wait_until test -e $FBWL_RUN/tbv-b1; ls $FBWL_RUN/tbv-b1 2>/dev/null | wc -l)" 1
I move $(mid button.one left) click 3
check "the right button: its third" "$(wait_until test -e $FBWL_RUN/tbv-b3; ls $FBWL_RUN/tbv-b3 2>/dev/null | wc -l)" 1
rm -f $FBWL_RUN/tbv-b1 $FBWL_RUN/tbv-b3
I move $(mid button.one left) click 2
check "the middle one (blank): nothing, no menu" "$(ls $FBWL_RUN/tbv-b1 $FBWL_RUN/tbv-b3 2>/dev/null | wc -l) $($H remote _menu)" "0 closed"
I move $(mid button.right left) click 3
check "the right button without a command: the toolbar menu" "$(wait_for open $H remote _menu)" open
$H remote HideMenus >/dev/null
check "Placement: twelve in the toolbar menu, as in the slit menu" "$($H remote _menutree | awk '/^    Placement\/$/ {p=1; next} p && /^      / {n++; next} p {p=0} END {print n+0}')" 24
$H stop >/dev/null 2>&1
kill $C1 $C2 2>/dev/null

# the right edge: reads downwards
init RightCenter
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
. $FBWL_RUN/fbwl-headless.env
check "RightCenter: at the right edge" "$(( $(gx) + $(gw) ))" "$OW"
check "windows are kept off it" "$(usable)" "0,0,$((OW - $(gw)))x$OH"
WAYLAND_DISPLAY=$WAYLAND_DISPLAY CSD_TITLE=first ./$B/tests/csd-client 120 0 & C1=$!
wait_for first focused_title >/dev/null
WAYLAND_DISPLAY=$WAYLAND_DISPLAY CSD_TITLE=second ./$B/tests/csd-client 120 0 & C2=$!
wait_for second focused_title >/dev/null; drawn
wait_until test -n "$(button_mid first)"
Y1=$(button_mid first | cut -d' ' -f2); Y2=$(button_mid second | cut -d' ' -f2)
check "the first one higher (it reads downwards)" "$([ "$Y1" -lt "$Y2" ] && echo yes)" yes
I move $(button_mid first) click 1
check "a click on its button focuses it" "$(wait_for first focused_title)" first
rm -f $FBWL_RUN/tbv-r1
I move $(mid button.right right) click 1
check "button.right clicked where it is" "$(wait_until test -e $FBWL_RUN/tbv-r1; ls $FBWL_RUN/tbv-r1 2>/dev/null | wc -l)" 1
rm -f $FBWL_RUN/tbv-r2
I move $(mid button.right right) click 2
check "\"a::b\": b is the middle button's" "$(wait_until test -e $FBWL_RUN/tbv-r2; ls $FBWL_RUN/tbv-r2 2>/dev/null | wc -l)" 1
$H stop >/dev/null 2>&1
kill $C1 $C2 2>/dev/null

# auto hidden: off its edge but for a few pixels, windows not kept off
init LeftTop
printf 'session.screen0.toolbar.autoHide: true\n' >> $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
. $FBWL_RUN/fbwl-headless.env
I move 600 400
check "LeftTop, auto hidden: at the top, off the left edge" "$(gy) $(wait_until test "$(gx)" -lt 0; [ "$(gx)" -lt 0 ] && [ $(( $(gx) + $(gw) )) -gt 0 ] && echo off)" "0 off"
check "nothing kept off" "$(usable)" "0,0,${OW}x$OH"
I move 1 100
check "the pointer at the edge: shown" "$(wait_for 0 gx)" 0
stopped
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer' $FBWL_RUN/fbwl-headless.log)" 0
exit $fail
