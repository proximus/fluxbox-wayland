#!/bin/sh
# fluxboxcmds.sh - fluxbox commands (#12): Focus and Activate with a
# pattern (the first window in the focus list that matches, as GoToWindow
# 1), without one the window they are for; RaiseLayer and LowerLayer with
# an offset in fluxbox' layer numbers (default 2: one named layer; 1 and 2
# one layer, 3 and 4 two; not past AboveDock or Desktop).
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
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

$H stop >/dev/null 2>&1
exit $fail
