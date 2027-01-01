#!/bin/sh
# trace.sh - FBWL_TRACE: debugging traces by category. xdg logs what a
# Wayland window is told (configure), acknowledges and commits, focus the
# window that gets the focus, place where a new window goes and why;
# categories not asked for stay quiet; unknown names are reported; FBWL_TRACE_X11=1
# (the older name) traces X11 windows and grabs.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
LOG=$FBWL_RUN/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
has() { grep -c -- "$1" $LOG | awk '{print ($1 > 0) ? "yes" : "no"}'; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh

# xdg (and a name that is no category); what is logged at the start is
# there when the compositor runs
FBWL_TRACE="xdg,focus,bogus" $H start >/dev/null 2>&1
check "the categories are logged" "$(has 'trace: xdg')" yes
check "an unknown category is reported" "$(has "FBWL_TRACE: no category 'bogus'")" yes
$H run "foot -T traced"; wait_for traced focused_title >/dev/null
check "focus: the window that gets it" "$(has "focus: \"traced\" (before: none)")" yes
check "the first commit (before its title)" "$(has "xdg foot#[0-9]* '[^']*': initial commit")" yes
$H remote "Maximize" >/dev/null; drawn
CFG=$(grep "xdg foot#[0-9]* 'traced': configure #[0-9]* [0-9]*x[0-9]* maximized" $LOG | tail -1)
check "the maximize configure" "$([ -n "$CFG" ] && echo yes || echo no)" yes
SERIAL=$(echo "$CFG" | sed 's/.*configure #\([0-9]*\) .*/\1/')
SIZE=$(echo "$CFG" | sed 's/.*configure #[0-9]* \([0-9]*x[0-9]*\) .*/\1/')
check "its acknowledgement" "$(has "xdg foot#[0-9]* 'traced': ack #$SERIAL\$")" yes
check "the commit at its size" "$(has "xdg foot#[0-9]* 'traced': commit $SIZE (configure #$SERIAL)")" yes
check "the window has that size" "$($H remote _windows | awk -F'\t' '/title=traced/ {print $11}')" "client=$SIZE"
check "no x11 trace" "$(has '] x11 0x')" no
check "no grab trace" "$(has '] grab: ')" no
$H stop

# place: where a new window goes and why
FBWL_TRACE=place $H start >/dev/null 2>&1
$H run "foot -T placed"; wait_for placed focused_title >/dev/null
check "place: the window, its spot and the reason" "$(has "place: \"[^\"]*\" [0-9]*x[0-9]* at -\?[0-9]*,-\?[0-9]*: [A-Za-z]")" yes
check "no xdg trace with place only" "$(has "] xdg ")" no
$H stop

# off: no trace lines
$H start >/dev/null 2>&1
$H run "foot -T untraced"; wait_for untraced focused_title >/dev/null
$H remote "Maximize" >/dev/null; drawn
check "no trace without FBWL_TRACE" "$(has '] xdg \|trace: ')" no
$H stop

# the older name
FBWL_TRACE_X11=1 $H start >/dev/null 2>&1
check "FBWL_TRACE_X11=1 is x11 and grab" "$(grep -o 'trace: .*' $LOG | head -1 | sed 's/ *$//')" "trace: x11 grab"
$H stop
exit $fail
