#!/bin/sh
# autoscale.sh - the scale without session.screen0.scale (#57): each monitor
# its own from its size and resolution. A headless output has no size, so
# FBWL_TEST_OUTPUT_MM gives it the one of a 32" monitor (699 x 395 mm):
# at 3840x2160 that is 140 dpi, scale 1.25. Another resolution gets its own
# scale with it; a setting wins, and without one again it is automatic.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
scale() { $H remote _outputs | head -1 | grep -o 'scale=[0-9.]*'; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
# a monitor is set up (its mode, its scale) when it comes, before the
# compositor runs; a mode is set when SetOutputMode returns
CFG=$FBWL_RUN/fbwl-autoscaletest
rm -rf $CFG; mkdir -p $CFG
printf 'session.menuFile: %s/menu\n' $CFG > $CFG/init
printf 'session.screen0.output.HEADLESS-1.mode:\t3840x2160\n' > $CFG/init-wayland
printf '[begin] (Test)\n[end]\n' > $CFG/menu
FBWL_TEST_OUTPUT_MM=699x395 FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
check "a 32\" 4K monitor without a setting: 1.25" "$(scale)" scale=1.25

# a setting wins; removed again: automatic
printf 'session.screen0.scale:\t2\n' >> $CFG/init-wayland
reconfigure
check "session.screen0.scale 2: 2" "$(scale)" scale=2
sed -i '/^session.screen0.scale:/d' $CFG/init-wayland
reconfigure
check "the line removed: automatic again (1.25)" "$(scale)" scale=1.25
printf 'session.screen0.scale:\tauto\n' >> $CFG/init-wayland
reconfigure
check "auto: the same" "$(scale)" scale=1.25

# another resolution: its scale with it (1920x1080 on 699 mm: 70 dpi, 1)
$H remote "SetOutputMode 1920x1080" >/dev/null
check "1920x1080 tried: scale 1 with it" "$($H remote _outputs | head -1 | cut -f2) $(scale)" "0,0,1920x1080 scale=1"
$H stop >/dev/null 2>&1

# a monitor that gives no size, or the aspect ratio as size: 1
FBWL_TEST_OUTPUT_MM=160x90 FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
check "a size of 160 x 90 mm (a TV's aspect ratio): 1" "$(scale)" scale=1
$H stop >/dev/null 2>&1

[ $fail = 0 ] && echo "all automatic scale tests passed"
exit $fail
