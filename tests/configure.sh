#!/bin/sh
# configure.sh - a Wayland window is told a size once: asked for the same
# size again while it has not answered (a client busy drawing, like mpv),
# no configure is sent again; another size is; after its answer, the size
# it has is not sent again either.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
LOG=$FBWL_RUN/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
configures() { tail -n +$(($1 + 1)) $LOG | grep -c "xdg slow#[0-9]* 'slow': configure #"; }

FBWL_TRACE=xdg $H start >/dev/null 2>&1; sleep 0.5
. $FBWL_RUN/fbwl-headless.env
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/slow-client 600 slow & P=$!
sleep 1
m=$(wc -l < $LOG)
$H remote "ResizeTo 500 300" >/dev/null; sleep 0.1
$H remote "ResizeTo 500 300" >/dev/null; sleep 0.1
$H remote "ResizeTo 500 300" >/dev/null; sleep 0.1
check "the same size asked three times before the answer: one configure" "$(configures $m)" 1
$H remote "ResizeTo 520 310" >/dev/null; sleep 0.1
check "another size: sent at once" "$(configures $m)" 2
SENT=$(tail -n +$((m + 1)) $LOG | grep "xdg slow#[0-9]* 'slow': configure #" | tail -1 | sed 's/.*configure #[0-9]* \([0-9]*x[0-9]*\).*/\1/')
sleep 1
check "the window has the size sent, after the answer" "$($H remote _windows | awk -F'\t' '/title=slow/ {print $11}')" "client=$SENT"
m=$(wc -l < $LOG)
$H remote "ResizeTo 520 310" >/dev/null; sleep 0.3
check "the size it has: not sent again" "$(configures $m)" 0
kill $P 2>/dev/null
$H stop
exit $fail
