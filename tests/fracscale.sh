#!/bin/sh
# fracscale.sh - a new window knows the monitor's fractional scale at its
# first configure, before it is shown (mpv chose its window size by the
# integer wl_output scale before: a 4K video at scale 1.25 in a window of
# 1920 instead of 3072 wide).
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
CFG=$FBWL_RUN/fbwl-fracscaletest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\n' $CFG > $CFG/init
printf 'session.screen0.scale:\t1.25\n' > $CFG/init-wayland
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5
. $FBWL_RUN/fbwl-headless.env
check "the monitor at 1.25" "$($H remote _outputs | grep -o 'scale=[0-9.]*' | head -1)" scale=1.25
CSD_SCALE=1 WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 2 0 > $CFG/out 2>&1
check "a new window: the fractional scale at its first configure" "$(grep '^scale at configure' $CFG/out)" "scale at configure: 1.25"
$H stop >/dev/null 2>&1; sleep 0.5
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer' $FBWL_RUN/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all fractional scale tests passed"
exit $fail
