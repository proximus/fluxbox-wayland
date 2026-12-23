#!/bin/sh
# tooltip.sh - the whole title of an iconbar button or a tab whose text is
# cut off, after session.screen0.tooltipDelay ms (fluxbox' tooltips): not
# for a title that fits, gone when the pointer leaves, on a click (until the
# pointer is on something else) and when the title changes; never with -1.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
tip() { $H remote _tooltip | tr '\t' '\n' | sed -n "s/^$1=//p"; }
field() { $H remote _iconbar | awk -F'\t' -v t="$1" -v f="$2" '$1==t { for (i=2;i<=NF;i++) if (index($i, f"=")==1) print substr($i, length(f)+2) }'; }
# the pointer on the middle of the iconbar button with that title
onbtn() {
    x=$(field "$1" x); w=$(field "$1" w)
    y=$($H remote _toolbar | tr '\t' '\n' | sed -n 's/^geom=//p' | cut -d, -f2)
    I move $((x + w / 2)) $((y + 8))
}
# the pointer on the middle of the titlebar of the window with that title
ontitle() {
    g=$($H remote _windows | awk -F'\t' -v t="title=$1" '{ok=0; g=""; for (i=1;i<=NF;i++) { if ($i==t) ok=1; if (index($i,"geom=")==1) g=substr($i,6) } if (ok) print g}')
    x=$(echo "$g" | cut -d, -f1); y=$(echo "$g" | cut -d, -f2); w=$(echo "$g" | cut -d, -f3 | cut -dx -f1)
    I move $((x + w / 2)) $((y + 8))
}
LONG="a window title that is much too long for its iconbar button and its titlebar, so that it is cut off"
CFG=/tmp/fbwl-tooltiptest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.keyFile: %s/keys\nsession.screen0.tooltipDelay: 300\nsession.screen0.toolbar.tools: iconbar, clock\nsession.screen0.iconbar.mode: {static groups} (workspace)\nsession.screen0.iconbar.alignment: Left\nsession.screen0.iconbar.iconWidth: 150\n' $CFG $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5
. /tmp/fbwl-headless.env
CSD_TITLE=short WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 & A=$!
sleep 0.5; $H remote "MoveTo 20 20" >/dev/null
CSD_TITLE="$LONG" CSD_TITLE2=tiny WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 & L=$!
sleep 0.5; $H remote "MoveTo 400 300" >/dev/null; sleep 0.3

# the iconbar
onbtn "$LONG"
check "on a cut off button: waits for tooltipDelay" "$(tip shown)$(tip pending)" 01
sleep 0.5
check "then the whole title" "$(tip shown) $(tip text)" "1 $LONG"
check "near the pointer" "$([ "$(tip y)" -lt 760 ] && [ "$(tip y)" -gt 400 ] && echo yes)" yes
onbtn short; sleep 0.5
check "a title that fits: none" "$(tip shown)$(tip pending)" 00
I move 600 100; sleep 0.5
check "the pointer elsewhere: none" "$(tip shown)" 0
onbtn short; I click 1; sleep 0.3 # the other window focused: a click on this one focuses it
onbtn "$LONG"; sleep 0.5
check "back on it: shown" "$(tip shown)" 1
I click 1; sleep 0.5
check "a click: gone and not again while on it" "$(tip shown)$(tip pending)" 00
onbtn short; sleep 0.1; onbtn "$LONG"; sleep 0.5
check "on another and back: again" "$(tip shown)" 1

# the title changes: gone, the new one fits
kill -USR1 $L; sleep 0.5
check "the title changed: gone" "$(tip shown)$(tip pending)" 00
check "and the button has the new one" "$(field tiny w | grep -c .)" 1

# a tab (the titlebar label) that is cut off
kill $L 2>/dev/null; wait $L 2>/dev/null
CSD_TITLE="$LONG" WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 & L=$!
sleep 0.5; $H remote "MacroCmd {MoveTo 400 300} {ResizeTo 200 120}" >/dev/null; sleep 0.3
ontitle "$LONG"; sleep 0.5
check "a cut off tab: the whole title" "$(tip shown) $(tip text)" "1 $LONG"
ontitle short; sleep 0.5
check "a tab that fits: none" "$(tip shown)$(tip pending)" 00

# tooltipDelay -1: never
$H remote "SetResourceValue session.screen0.tooltipDelay -1" >/dev/null; sleep 0.3
onbtn "$LONG"; sleep 0.6
check "tooltipDelay -1: never" "$(tip shown)$(tip pending)" 00
$H remote "SetResourceValue session.screen0.tooltipDelay 0" >/dev/null; sleep 0.3
onbtn short; sleep 0.1; onbtn "$LONG"; sleep 0.2
check "tooltipDelay 0: at once" "$(tip shown)" 1

kill $A $L 2>/dev/null
$H stop >/dev/null 2>&1; sleep 0.5
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer' /tmp/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all tooltip tests passed"
exit $fail
