#!/bin/sh
# attach.sh - Attach (pattern) like fluxbox' AttachCmd: the matching windows
# become one tab group, in the window of the one focused most recently; one
# match changes nothing; the focused window is not taken unless it matches.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
W() { $H remote _windows; }
count() { W | grep -c .; }
tabsof() { W | awk -F'\t' -v t="title=$1" '{ for (i=1;i<=NF;i++) if ($i==t) for (j=1;j<=NF;j++) if (index($j,"tabs=")==1) print substr($j,6) }'; }
focusedtitle() { W | awk -F'\t' '$3=="focused=1" { for (i=1;i<=NF;i++) if (index($i,"title=")==1) print substr($i,7) }'; }
CFG=/tmp/fbwl-attachtest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\n' $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5

$H run "foot -T aa"; sleep 1.2
$H run "foot -T bb"; sleep 1.2
$H run "foot -T other"; sleep 1.2        # focused, matches none of the patterns
check "three windows" "$(count)" 3

$H remote "Attach (title=aa)" >/dev/null; sleep 0.4
check "one match: nothing changes" "$(count)" 3
check "and the focused window is not taken" "$(tabsof other)" 1

$H remote "Attach (title=aa|bb)" >/dev/null; sleep 0.5
check "two matches: one window less" "$(count)" 2
# bb was focused after aa: its window keeps the group (shows bb)
check "the group is in bb's window" "$(tabsof bb)" 2
check "the focused window stays on its own" "$(tabsof other)" 1
check "and keeps the focus" "$(focusedtitle)" other

# a third window joins an existing group
$H run "foot -T cc"; sleep 1.2
$H remote "Attach (title=aa|bb|cc)" >/dev/null; sleep 0.5
check "a third one: one group with three tabs" "$(W | awk -F'\t' '$8=="tabs=3"' | grep -c .)" 1
check "two windows left" "$(count)" 2

$H stop >/dev/null 2>&1
check "no crash" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer|runtime error' /tmp/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all attach tests passed"
exit $fail
