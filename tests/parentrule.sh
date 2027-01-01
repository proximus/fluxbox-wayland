#!/bin/sh
# parentrule.sh - the apps file's [Parent] {focused}: a dialog whose program
# names no parent (Firefox's second Primary Password dialog) belongs to the
# focused window, if that is the same program's: centred over it, on its
# workspace; another program's window or one the rule does not match is
# placed as any; the parent closed, the dialog has none; a value that is not
# focused is reported.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
# a field of the window with that title
wfield() { $H remote _windows | awk -F'\t' -v t="title=$1" -v f="$2" '{ok=0; v=""; for (i=1;i<=NF;i++) { if ($i==t) ok=1; if (index($i,f"=")==1) v=substr($i,length(f)+2) } if (ok) print v}'; }
centre() { wfield "$1" geom | awk -F'[,x]' '{printf "%d,%d", $1 + $3 / 2, $2 + $4 / 2}'; }
near() { # two centres within 3 pixels
    echo "$1 $2" | awk '{split($1,a,","); split($2,b,","); dx=a[1]-b[1]; dy=a[2]-b[2]; print (dx*dx <= 9 && dy*dy <= 9) ? "yes" : "no " $1 " " $2}'
}
. tests/lib/wait.sh
. tests/lib/fbwl.sh
CFG=$FBWL_RUN/fbwl-parentruletest
rm -rf $CFG; mkdir -p $CFG
printf '[app] (title=dlg.*)\n  [Parent]\t{focused}\n[end]\n[app] (title=wrong)\n  [Parent]\t{opener}\n[end]\n' > $CFG/apps
printf 'session.appsFile: %s/apps\n' $CFG > $CFG/init
FBWL_TRACE=place FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1

# the program's window, away from where a new window goes; the
# headless monitor is 1280x720: the dialog centred over it fits on it
$H run "foot -a fbwlapp -T main"; wait_for main focused_title >/dev/null
$H remote "ResizeTo 1000 700" >/dev/null; $H remote "MoveTo 200 0" >/dev/null; drawn
$H run "foot -a fbwlapp -T dlg1"; wait_for dlg1 focused_title >/dev/null; drawn
check "the same program's window: its parent" "$(wfield dlg1 parent)" main
check "centred over it" "$(near "$(centre dlg1)" "$(centre main)")" yes
check "the trace says the rule" "$(grep -c 'place: "dlg1" .*centred over its parent "main" (the apps file.s \[Parent\])' $FBWL_RUN/fbwl-headless.log)" 1
check "main, a window the rule does not match: none" "$(wfield main parent)" ""

# another program's window: placed as any, no parent
$H remote "NextWindow (title=main)" >/dev/null; wait_for main focused_title >/dev/null
$H run "foot -a otherapp -T dlg2"; wait_for dlg2 focused_title >/dev/null; drawn
check "another program's: no parent" "$(wfield dlg2 parent)" ""
check "not centred over main" "$(near "$(centre dlg2)" "$(centre main)" | cut -c1-2)" no

# the parent closed: the dialog stays, without one
$H remote "NextWindow (title=main)" >/dev/null; wait_for main focused_title >/dev/null
$H remote Close >/dev/null
main_gone() { [ -z "$(wfield main geom)" ]; }
wait_until main_gone
check "the parent gone: dlg1 has none" "$(wfield dlg1 parent)" ""
check "the compositor runs" "$($H remote _ping)" pong

# a value that is not focused
$H run "foot -a fbwlapp -T wrong"; wait_for wrong focused_title >/dev/null
check "[Parent] {opener} reported" "$(grep -c 'apps: \[Parent\] {opener}: focused' $FBWL_RUN/fbwl-headless.log)" 1
check "and no parent" "$(wfield wrong parent)" ""
$H stop
exit $fail
