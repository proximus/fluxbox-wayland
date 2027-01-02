#!/bin/sh
# fluxboxcmds.sh - fluxbox commands (#12): Focus and Activate with a
# pattern (the first window in the focus list that matches, as GoToWindow
# 1), without one the window they are for; RaiseLayer and LowerLayer with
# an offset in fluxbox' layer numbers (default 2: one named layer; 1 and 2
# one layer, 3 and 4 two; not past AboveDock or Desktop). ClientPatternTest
# and fluxbox-remote-wayland result: the windows that match (an X11
# window's id, "wayland" for a Wayland one, and the title), 0 for none, -1
# and the column for a pattern that cannot be read.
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
wfield() { $H remote _windows | awk -F'\t' -v t="title=$1" -v f="$2" '{ok=0; v=""; for (i=1;i<=NF;i++) { if ($i==t) ok=1; if (index($i,f"=")==1) v=substr($i,length(f)+2) } if (ok) print v}'; }
CFG=$FBWL_RUN/fbwl-fluxboxcmdstest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\n' $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1

$H run "foot -a alpha -T alpha"; wait_for alpha focused_title >/dev/null
$H run "foot -a beta -T beta"; wait_for beta focused_title >/dev/null
$H run "foot -a gamma -T gamma"; wait_for gamma focused_title >/dev/null

# Focus / Activate with a pattern
$H remote "Activate (class=alpha)" >/dev/null
check "Activate (class=alpha): alpha" "$(wait_for alpha focused_title)" alpha
$H remote "Focus (title=beta)" >/dev/null
check "Focus (title=beta): beta" "$(wait_for beta focused_title)" beta
$H remote "Activate (class=nothing)" >/dev/null
check "a pattern that matches none: the focus stays" "$(focused_title)" beta
# without one: the window it is for (the focused one)
$H remote "Activate" >/dev/null
check "Activate alone: the focused window stays" "$(focused_title)" beta

# RaiseLayer / LowerLayer [N] (on the focused window, beta)
layer() { wfield beta layer; }
$H remote "RaiseLayer" >/dev/null
check "RaiseLayer: Normal to Top" "$(wait_for Top layer)" Top
$H remote "LowerLayer" >/dev/null
check "LowerLayer: back to Normal" "$(wait_for Normal layer)" Normal
$H remote "RaiseLayer 1" >/dev/null
check "RaiseLayer 1: above Normal, Top" "$(wait_for Top layer)" Top
$H remote "LowerLayer 3" >/dev/null
check "LowerLayer 3: two layers down, Bottom" "$(wait_for Bottom layer)" Bottom
$H remote "RaiseLayer 4" >/dev/null
check "RaiseLayer 4: two layers up, Top" "$(wait_for Top layer)" Top
$H remote "RaiseLayer 20" >/dev/null
check "RaiseLayer 20: not past AboveDock" "$(wait_for AboveDock layer)" AboveDock
$H remote "LowerLayer 20" >/dev/null
check "LowerLayer 20: not past Desktop" "$(wait_for Desktop layer)" Desktop
$H remote "RaiseLayer -2" >/dev/null
check "RaiseLayer -2 lowers (it is at the bottom: stays)" "$(layer)" Desktop
$H remote "LowerLayer -4" >/dev/null
check "LowerLayer -4: two layers up, Normal" "$(wait_for Normal layer)" Normal

# ClientPatternTest, then result
result() { $H remote "ClientPatternTest $1" >/dev/null; $H remote result; }
tab=$(printf '\t')
check "ClientPatternTest (class=alpha): it" "$(result '(class=alpha)')" "wayland${tab}alpha"
check "two windows: a line each, in the focus order (beta focused)" \
    "$(result '(class=alpha|beta)' | cut -f2 | tr '\n' ' ')" "beta alpha "
check "{static}: in the order opened" "$(result '{static} (class=alpha|beta)' | cut -f2 | tr '\n' ' ')" "alpha beta "
check "none matches: 0" "$(result '(class=nothing)')" 0
check "a pattern that cannot be read: -1 and where" "$(result '(class=alpha) (title=x')" "-1${tab}14"
check "no pattern: -1 0" "$(result '')" "-1${tab}0"
# an X11 window: its window id, as xwininfo has it
. $FBWL_RUN/fbwl-headless.env
DISPLAY=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' $LOG | head -1)
export WAYLAND_DISPLAY DISPLAY
if timeout 10 xwininfo -root >/dev/null 2>&1; then
    ./$B/tests/x11-position 100 100 none x11pat & X=$!
    wait_for 1 sh -c "$H remote _windows | grep -c title=x11pat" >/dev/null
    xid=$(xwininfo -name x11pat | sed -n 's/.*Window id: \(0x[0-9a-f]*\).*/\1/p')
    check "an X11 window: its window id" "$(result '(title=x11pat)')" "$(printf '0x%x' $xid)${tab}x11pat"
    kill $X 2>/dev/null; wait $X 2>/dev/null
else
    echo "skip an X11 window: XWayland not usable here"
fi

$H stop >/dev/null 2>&1
exit $fail
