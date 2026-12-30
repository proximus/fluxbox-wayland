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
. tests/lib/wait.sh
. tests/lib/fbwl.sh
focused() { $H remote _windows | awk -F'\t' '$3=="focused=1" { for (i=1;i<=NF;i++) if (index($i,"title=")==1) print substr($i,7) }'; }
titled() { $H remote _windows | awk -F'\t' -v t="title=$1" '{ for (i=1;i<=NF;i++) if ($i==t) c++ } END { print c+0 }'; }
configuring() { $H remote _windows | awk -F'\t' -v t="title=$1" '{ok=0; v=""; for (i=1;i<=NF;i++) { if ($i==t) ok=1; if (index($i,"configuring=")==1) v=substr($i,13) } if (ok) print v}'; }
# shown, and its text; shown and pending (waiting for tooltipDelay): a
# tooltip that is neither does not come without the pointer moving
shown_text() { echo "$(tip shown) $(tip text)"; }
shown_pending() { echo "$(tip shown)$(tip pending)"; }
LONG="a window title that is much too long for its iconbar button and its titlebar, so that it is cut off"
CFG=/tmp/fbwl-tooltiptest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.keyFile: %s/keys\nsession.screen0.tooltipDelay: 300\nsession.screen0.toolbar.tools: iconbar, clock\nsession.screen0.iconbar.mode: {static groups} (workspace)\nsession.screen0.iconbar.alignment: Left\nsession.screen0.iconbar.iconWidth: 150\n' $CFG $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
. /tmp/fbwl-headless.env
CSD_TITLE=short WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 & A=$!
wait_for short focused >/dev/null; $H remote "MoveTo 20 20" >/dev/null
CSD_TITLE="$LONG" CSD_TITLE2=tiny WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 & L=$!
wait_for "$LONG" focused >/dev/null; $H remote "MoveTo 400 300" >/dev/null

# the iconbar
onbtn "$LONG"
check "on a cut off button: waits for tooltipDelay" "$(tip shown)$(tip pending)" 01
check "then the whole title" "$(wait_for "1 $LONG" shown_text)" "1 $LONG"
check "near the pointer" "$([ "$(tip y)" -lt 760 ] && [ "$(tip y)" -gt 400 ] && echo yes)" yes
onbtn short
check "a title that fits: none" "$(shown_pending)" 00
I move 600 100
check "the pointer elsewhere: none" "$(tip shown)" 0
onbtn short; I click 1 # the other window focused: a click on this one focuses it
wait_for short focused >/dev/null
onbtn "$LONG"
check "back on it: shown" "$(wait_for 1 tip shown)" 1
I click 1
check "a click: gone and not again while on it" "$(shown_pending)" 00
onbtn short; onbtn "$LONG"
check "on another and back: again" "$(wait_for 1 tip shown)" 1

# the title changes: gone, the new one fits
kill -USR1 $L
check "the title changed: gone" "$(wait_for 00 shown_pending)" 00
check "and the button has the new one" "$(field tiny w | grep -c .)" 1

# a tab (the titlebar label) that is cut off
kill $L 2>/dev/null; wait $L 2>/dev/null; wait_for 0 titled tiny >/dev/null
CSD_TITLE="$LONG" WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 120 0 & L=$!
wait_for "$LONG" focused >/dev/null; $H remote "MacroCmd {MoveTo 400 300} {ResizeTo 200 120}" >/dev/null
wait_for 0 configuring "$LONG" >/dev/null
ontitle "$LONG"
check "a cut off tab: the whole title" "$(wait_for "1 $LONG" shown_text)" "1 $LONG"
ontitle short
check "a tab that fits: none" "$(shown_pending)" 00

# tooltipDelay -1: never
# SetResourceValue reconfigures
reloaded $H remote "SetResourceValue session.screen0.tooltipDelay -1" >/dev/null
onbtn "$LONG"
check "tooltipDelay -1: never" "$(shown_pending)" 00
reloaded $H remote "SetResourceValue session.screen0.tooltipDelay 0" >/dev/null
onbtn short; onbtn "$LONG"
check "tooltipDelay 0: at once" "$(wait_for 1 tip shown)" 1

kill $A $L 2>/dev/null
running() { pgrep -f 'build[^ ]*/fluxbox-wayland -d' >/dev/null && echo running || echo exited; }
$H stop >/dev/null 2>&1; wait_for exited running >/dev/null
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer' /tmp/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all tooltip tests passed"
exit $fail
