#!/bin/sh
# slit.sh - X11 dock apps (mapped withdrawn, like gkrellm -w) go into the
# slit at session.screen0.slit.placement instead of becoming windows; the
# slit reserves its edge (not with maxOver or autoHide), follows a dock
# app's new size, orders the dock apps like the slitlist file (and adds new
# ones to it), hides itself with autoHide and goes away with its last dock
# app.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
slitf() { $H remote _slit | head -1 | tr '\t' '\n' | sed -n "s/^$1=//p"; }
items() { $H remote _slit | tail -n +2 | tr '\t' ' ' | tr '\n' ';'; }
usable() { $H remote _outputs | head -1 | tr '\t' '\n' | sed -n 's/^usable=//p'; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
# the size of the slit's first dock app
item1() { $H remote _slit | sed -n 2p | cut -f2 | cut -d, -f3; }
CFG=$FBWL_RUN/fbwl-slittest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n  [config] (Configuration)\n[end]\n' > $CFG/menu
init() {
    printf 'session.menuFile: %s/menu\nsession.keyFile: %s/keys\nsession.slitlistFile: %s/slitlist\n' $CFG $CFG $CFG > $CFG/init
    printf 'session.screen0.toolbar.visible: false\nsession.styleFile: %s/data/styles/bloe\n' "$PWD" >> $CFG/init
    printf 'session.screen0.slit.%s\n' "$@" >> $CFG/init
}
start() {
    FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
    . $FBWL_RUN/fbwl-headless.env
    X=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' $FBWL_RUN/fbwl-headless.log | head -1)
}
# waitdock NAME OUT PID: up to 10 s (slow machines) until the dock app is in
# the slit (or, wrongly, a window); if not and FBWL_TEST_DIAG=1 (the CI sets
# it), what happened
waitdock() {
    for i in $(seq 1 500); do
        $H remote _slit | tail -n +2 | cut -f1 | grep -qx "$1" && return 0
        $H remote _windows | grep -q "app=$1" && break
        sleep 0.02
    done
    echo "   dock app $1 is not in the slit"
    [ "${FBWL_TEST_DIAG:-0}" = 1 ] || return 1
    echo "   what happened (FBWL_TEST_DIAG=1):"
    echo "   x11-icon: $(tr '\n' ' ' < $2) (running: $(kill -0 $3 2>/dev/null && echo yes || echo no))"
    $H remote _windows | sed 's/^/   window: /'
    WID=$(head -1 $2)
    if [ -n "$WID" ]; then
        DISPLAY=$X xwininfo -id "$WID" 2>&1 | grep -E 'Map State|Absolute|Width|Height|Override' | sed 's/^ */   xwininfo: /'
        DISPLAY=$X xprop -id "$WID" WM_STATE WM_HINTS 2>&1 | sed 's/^/   xprop: /'
    fi
    # everything the compositor logged from XWayland's start on
    sed -n '/Starting Xwayland/,$p' $FBWL_RUN/fbwl-headless.log | sed 's/^/   log: /' | head -80
    return 1
}
init "placement: LeftCenter" "autoHide: false" "maxOver: false"
start
if ! DISPLAY=$X timeout 10 sh -c 'xdpyinfo >/dev/null 2>&1 || xwininfo -root >/dev/null 2>&1'; then
    echo "skip XWayland not usable here"
    $H stop >/dev/null 2>&1
    exit 0
fi
FULL=$($H remote _outputs | head -1 | cut -f2)
OW=$(echo "$FULL" | cut -d, -f3 | cut -dx -f1); OH=$(echo "$FULL" | cut -dx -f2)

check "no dock apps: no slit" "$(slitf visible)" 0
DISPLAY=$X ./$B/tests/x11-icon 60 fbwl-dock1 dock 64x64 > $CFG/dock1.out 2>&1 & D1=$!
waitdock fbwl-dock1 $CFG/dock1.out $D1
check "a dock app: the slit is there" "$(slitf visible)" 1
check "it is no window" "$($H remote _windows | grep -c fbwl-dock1)" 0
G=$(slitf geom); SX=$(echo "$G" | cut -d, -f1); SY=$(echo "$G" | cut -d, -f2)
SW=$(echo "$G" | cut -d, -f3 | cut -dx -f1); SH=$(echo "$G" | cut -dx -f2)
check "LeftCenter: at the left edge" "$SX" 0
check "and centred" "$(( SY == (OH - SH) / 2 ))" 1
check "the dock app inside, its own size" "$($H remote _slit | sed -n 2p | cut -f2 | cut -d, -f3)" 64x64
check "the slit's edge is reserved" "$(usable | cut -d, -f1)" "$SW"

DISPLAY=$X ./$B/tests/x11-icon 60 fbwl-dock2 dock 48x32 > $CFG/dock2.out 2>&1 & D2=$!
waitdock fbwl-dock2 $CFG/dock2.out $D2
check "two dock apps, in the order they came" "$($H remote _slit | tail -n +2 | cut -f1 | tr '\n' ' ')" "fbwl-dock1 fbwl-dock2 "
check "the slitlist file has both" "$(tr '\n' ' ' < $CFG/slitlist)" "fbwl-dock1 fbwl-dock2 "

# a dock app that grows: the slit follows
H1=$(slitf geom | cut -dx -f2)
kill -USR1 $D1
check "a dock app's new size" "$(wait_for 64x128 item1)" 64x128
check "the slit grows with it" "$(( $(slitf geom | cut -dx -f2) - H1 ))" 64

# the menu (Configuration > Slit)
check "Configuration > Slit" "$($H remote _menutree | grep -c '^  Slit/')" 1

# placement, maxOver, autoHide from init
init "placement: RightBottom" "autoHide: false" "maxOver: true"
reconfigure
G=$(slitf geom); SX=$(echo "$G" | cut -d, -f1); SY=$(echo "$G" | cut -d, -f2)
SW=$(echo "$G" | cut -d, -f3 | cut -dx -f1); SH=$(echo "$G" | cut -dx -f2)
check "RightBottom: at the right bottom corner" "$((SX + SW)),$((SY + SH))" "$OW,$OH"
check "maxOver: no reserved edge" "$(usable)" "$FULL"
init "placement: RightBottom" "autoHide: true" "maxOver: false"
reconfigure
I move 200 200
check "autoHide: hidden" "$(wait_for 1 slitf hidden)" 1
check "only 2 pixels left at the edge" "$(slitf geom | cut -d, -f1)" "$((OW - 2))"
check "autoHide: no reserved edge" "$(usable)" "$FULL"
I move $((OW - 1)) $((OH - 10))
check "the pointer at the edge shows it" "$(wait_for 0 slitf hidden)" 0
I move 200 200
check "and away hides it again" "$(wait_for 1 slitf hidden)" 1
# autoRaise: above the dock layer while the pointer is on it (fluxbox)
init "placement: RightBottom" "autoHide: false" "maxOver: false" "autoRaise: true"
reconfigure
check "autoRaise: not raised" "$(slitf raised)" 0
G=$(slitf geom); SX=$(echo "$G" | cut -d, -f1); SY=$(echo "$G" | cut -d, -f2)
I move $((SX + 4)) $((SY + 4))
check "the pointer on it: raised" "$(wait_for 1 slitf raised)" 1
I move 200 200
check "away: back in its layer" "$(wait_for 0 slitf raised)" 0

# the order from the slitlist file at the next start
kill $D1 $D2 2>/dev/null; wait $D1 $D2 2>/dev/null
check "the last dock app gone: no slit" "$(wait_for 0 slitf visible)" 0
$H stop >/dev/null 2>&1
printf 'fbwl-dock2\nfbwl-dock1\n' > $CFG/slitlist
init "placement: LeftTop" "autoHide: false" "maxOver: false"
start
DISPLAY=$X ./$B/tests/x11-icon 60 fbwl-dock1 dock > $CFG/dock1.out 2>&1 & D1=$!
waitdock fbwl-dock1 $CFG/dock1.out $D1
DISPLAY=$X ./$B/tests/x11-icon 60 fbwl-dock2 dock > $CFG/dock2.out 2>&1 & D2=$!
waitdock fbwl-dock2 $CFG/dock2.out $D2
check "ordered like the slitlist" "$($H remote _slit | tail -n +2 | cut -f1 | tr '\n' ' ')" "fbwl-dock2 fbwl-dock1 "
kill $D1 $D2 2>/dev/null; wait $D1 $D2 2>/dev/null
$H stop >/dev/null 2>&1
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer' $FBWL_RUN/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all slit tests passed"
exit $fail
