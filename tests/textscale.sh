#!/bin/sh
# textscale.sh - pictures at a fractional scale are drawn at the scale in
# both directions, also when their size is no whole number of pixels at
# it: a toolbar 30 high at 1.25 is 37.5 pixels. Stretched to whole pixels
# (38 / 30 up, 1.25 across) its text was laid out wider than measured and
# the clock ended in "..." (round corners at radius 15, the toolbar as high
# as they need).
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
tb() { $H remote _toolbar | tr '\t' '\n' | sed -n "s/^$1=//p"; }
CFG=$FBWL_RUN/fbwl-textscaletest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
cat > $CFG/init <<EOF
session.menuFile: $CFG/menu
session.styleOverlay: $CFG/overlay
session.screen0.strftimeFormat: %d %b, %a %02k:%M:%S
session.screen0.toolbar.tools: workspacename, iconbar, clock
session.screen0.toolbar.widthPercent: 90
EOF
printf 'session.screen0.scale:\t1.25\nsession.screen0.output.HEADLESS-1.mode:\t3840x2160\n' > $CFG/init-wayland
for r in 15 16; do
    printf 'toolbar.roundCorners:\tTopLeft TopRight BottomLeft BottomRight\ntoolbar.roundCorners.radius:\t%s\ntoolbar.font:\tDejaVu Sans-10\ntoolbar.clock.font:\tDejaVu Sans-10\n' $r > $CFG/overlay
    FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
    wait_for 0 tb clockcut >/dev/null
    h=$(tb geom | sed 's/.*x//')
    check "radius $r: the toolbar $((2 * r)) high" "$h" $((2 * r))
    check "radius $r: the clock shows all of its text" "$(tb clockcut)" 0
    $H stop >/dev/null 2>&1
done
exit $fail
