#!/bin/sh
# colormanagement.sh - color management for programs (color-management-v1,
# #5): with a renderer that converts (Vulkan) programs are offered
# wp_color_manager_v1 and the scene shows their pictures as they are
# encoded; with another one (the software renderer here) they are not
# offered it (they draw in SDR as before), and the log says why. The
# Vulkan side is tested at the desk (wayland-info, mpv with an HDR video).
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
LOG=$FBWL_RUN/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
CFG=$FBWL_RUN/fbwl-colormanagementtest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\n' $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1
. $FBWL_RUN/fbwl-headless.env

check "the software renderer: said in the log" \
    "$(grep -c 'color management for programs (color-management-v1): needs the Vulkan renderer' $LOG)" 1
# the globals a program sees (it is shown 1 s, then ends)
CSD_GLOBALS=1 WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 1 0 > $CFG/globals
check "a program sees the compositor's globals" "$(grep -c '^global wl_compositor$' $CFG/globals)" 1
check "and no wp_color_manager_v1" "$(grep -c '^global wp_color_manager_v1$' $CFG/globals)" 0

stopped
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer|runtime error' $LOG)" 0
[ $fail -eq 0 ] && echo "all color management tests passed"
exit $fail
