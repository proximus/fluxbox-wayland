#!/bin/sh
# outputmode.sh - trying a display mode (Configuration > Display, or
# SetOutputMode): applied at once, back to the previous one after 15 s unless
# kept, and a kept one is saved as session.screen0.output.<name>.mode in
# init-wayland and used at the next start. (Headless outputs take any size.)
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
LOG=$FBWL_RUN/fbwl-headless.log
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
size() { $H remote _outputs | awk '{print $2}' | cut -d, -f3; }
CFG=$FBWL_RUN/fbwl-outputmodetest
rm -rf $CFG; mkdir -p $CFG
printf 'session.keyFile: %s/keys\n' $CFG > $CFG/init
printf '! test\n' > $CFG/init-wayland
start() { FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5; }
start
check "the headless output is 1280x720" "$(size)" 1280x720
$H remote "SetOutputMode HEADLESS-1 1024x768@60" >/dev/null; sleep 0.5
check "SetOutputMode applies the mode at once" "$(size)" 1024x768
check "and asks to keep it" "$($H remote _menu)" open
sleep 16
check "not kept: back to the previous mode after 15 s" "$(size)" 1280x720
check "and nothing saved" "$(grep -c 'output.HEADLESS-1.mode' $CFG/init-wayland)" 0
$H remote "SetOutputMode 1024x768" >/dev/null; sleep 0.5   # one output: the name may be left out
I key Down \; key Return; sleep 0.5                         # "Keep ..."
check "kept" "$(size)" 1024x768
# (headless outputs have no refresh rate)
check "saved in init-wayland" "$(sed -n 's/^session.screen0.output.HEADLESS-1.mode:[[:space:]]*//p' $CFG/init-wayland)" 1024x768
check "the rest of init-wayland is kept" "$(head -1 $CFG/init-wayland)" "! test"
sleep 16
check "a kept mode stays" "$(size)" 1024x768
$H remote "SetOutputMode HEADLESS-1 nonsense" >/dev/null; sleep 0.3
check "a wrong mode changes nothing" "$(size)" 1024x768
$H stop
start
check "the saved mode is used at the next start" "$(size)" 1024x768
$H stop
exit $fail
