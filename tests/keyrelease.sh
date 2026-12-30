#!/bin/sh
# keyrelease.sh - a key whose press a binding took is not "held" for the
# window that gets the focus: Alt+Tab from an X11 window to another left Tab
# held for the new one, X11 repeated it, and Steam (Chromium) kept moving
# its focus through the page - it scrolled down and up by itself until Tab
# was pressed again. Needs XWayland.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
LOG=$FBWL_RUN/fbwl-headless.log
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
CFG=$FBWL_RUN/fbwl-keyreleasetest
rm -rf $CFG; mkdir -p $CFG
printf 'Mod1 Tab :NextWindow {groups}\n' > $CFG/keys
printf 'session.keyFile: %s/keys\n' $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5
. $FBWL_RUN/fbwl-headless.env
DISPLAY=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' $LOG | head -1)
export WAYLAND_DISPLAY DISPLAY
if ! timeout 10 xwininfo -root >/dev/null 2>&1; then
    echo "skip XWayland not usable here"; $H stop; exit 0
fi
X11_ANIMATE_KEYS=1 ./$B/tests/x11-animate 9 first > $FBWL_RUN/fbwl-first.out & A1=$!
sleep 1.5
X11_ANIMATE_KEYS=1 ./$B/tests/x11-animate 7.5 second > $FBWL_RUN/fbwl-second.out & A2=$!
sleep 1.5
$H remote "NextWindow (title=first)" >/dev/null; sleep 0.5    # "first" focused
# Alt+Tab, Tab held for 1.5 s (X11 would repeat it 30 times)
I keydown Mod1+Tab \; wait 1500 \; keyup Mod1+Tab; sleep 0.3
check "Alt+Tab moved the focus" "$($H remote _windows | awk -F'\t' '/focused=1/' | grep -c 'title=second')" 1
wait $A1 $A2
check "the window that got the focus saw no Tab" "$(sed -n 's/^second tabs //p' $FBWL_RUN/fbwl-second.out)" 0
check "the other one neither (the binding took it)" "$(sed -n 's/^first tabs //p' $FBWL_RUN/fbwl-first.out)" 0
$H stop
exit $fail
