#!/bin/sh
# fpstool.sh - the toolbar's fps tool (#60): the frames per second the
# toolbar's monitor gets, in toolbar.fpsFormat. An idle desktop held
# steady (adaptive sync counted as on: FBWL_TEST_OUTPUT_VRR=1) shows the
# headless monitor's rate; with adaptive sync following what is drawn
# (true) an idle desktop shows about nothing.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
fps() { $H remote _toolbar | tr '\t' '\n' | sed -n 's/^fps=//p'; }
num() { fps | grep -o '^[0-9]*'; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
# the rate is counted over a second, the tool shows the last one: 3 s each
# for a settled rate
CFG=$FBWL_RUN/fbwl-fpstooltest
rm -rf $CFG; mkdir -p $CFG
printf 'session.screen0.toolbar.tools: workspacename, iconbar, fps, clock\n' > $CFG/init
printf '! test\n' > $CFG/init-wayland
FBWL_TEST_OUTPUT_VRR=1 FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1; sleep 3
check "the tool shows frames per second" "$(fps | sed 's/^[0-9]*/N/')" "N fps"
check "an idle desktop held steady: the monitor's rate (about 60)" \
      "$(n=$(num); [ "$n" -ge 40 ] && [ "$n" -le 70 ] && echo steady || echo "$n")" steady
printf 'session.screen0.toolbar.tools: workspacename, iconbar, fps, clock\nsession.screen0.toolbar.fpsFormat: %%d Hz\n' > $CFG/init
printf '! test\nsession.screen0.output.HEADLESS-1.adaptiveSync:\ttrue\n' > $CFG/init-wayland
$H remote Reconfigure >/dev/null; sleep 3
check "its format" "$(fps | sed 's/^[0-9]*/N/')" "N Hz"
check "true: an idle desktop gets about no frames" "$(n=$(num); [ "$n" -le 5 ] && echo idle || echo "$n")" idle
printf 'session.screen0.toolbar.tools: workspacename, iconbar, clock\n' > $CFG/init
reconfigure
check "without the tool: nothing" "$(fps)" ""
$H stop
exit $fail
