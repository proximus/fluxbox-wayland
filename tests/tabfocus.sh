#!/bin/sh
# tabfocus.sh - session.screen0.tabFocusModel: with SloppyTabFocus the tab
# under the pointer becomes the window's active client without a click (the
# window keeps its focus state); with ClickToTabFocus (the default) hovering
# a tab changes nothing.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
W() { $H remote _windows; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
# a field of the window with the given title among its tabs (the window line
# shows the active client's title, so look it up by the window id)
field() { W | awk -F'\t' -v id="$1" -v f="$2" '$1==id { for (i=1;i<=NF;i++) if (index($i, f"=")==1) print substr($i, length(f)+2) }'; }
idof() { W | awk -F'\t' -v t="title=$1" '{ for (i=1;i<=NF;i++) if ($i==t) print $1 }'; }
CFG=/tmp/fbwl-tabfocustest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.screen0.tabFocusModel: SloppyTabFocus\nsession.screen0.focusModel: ClickFocus\n' $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5

$H run "foot -T tabA"; sleep 1.2
$H run "foot -T tabB"; sleep 1.2
$H remote "Attach (title=tabA|tabB)" >/dev/null; sleep 0.4   # one group in tabB's window (focused last)
id=$(idof tabB)
check "one window with two tabs" "$(field "$id" tabs)" 2
g=$(field "$id" geom)
x=$(echo "$g" | cut -d, -f1); y=$(echo "$g" | cut -d, -f2); w=$(echo "$g" | cut -d, -f3 | cut -dx -f1)
# the two tabs share the titlebar label: one on the left half, one on the right
ty=$((y + 8)); lx=$((x + w * 3 / 10)); rx=$((x + w * 7 / 10))
I move $lx $ty; sleep 0.3; left=$(field "$id" title)
I move $rx $ty; sleep 0.3; right=$(field "$id" title)
check "hovering the other tab switches to it" "$(echo "$left $right" | tr ' ' '\n' | sort | tr '\n' ' ')" "tabA tabB "
I move $lx $ty; sleep 0.3
check "and back" "$(field "$id" title)" "$left"
check "no click needed: the window stays focused" "$(field "$id" focused)" 1

# an unfocused window: its tab switches, it does not get the focus
$H run "foot -T other"; sleep 1.2
$H remote "MoveTo 600 400" >/dev/null; sleep 0.3
o=$(idof other)
check "another window has the focus" "$(field "$o" focused)" 1
I move $rx $ty; sleep 0.3
check "hovering a tab of an unfocused window switches it" "$(field "$id" title)" "$right"
check "and leaves the focus where it was (ClickFocus)" "$(field "$o" focused)" 1

# ClickToTabFocus: hovering does nothing
$H remote "SetResourceValue session.screen0.tabFocusModel ClickToTabFocus" >/dev/null; sleep 0.4
check "SetResourceValue saves it in init" "$(grep -c '^session.screen0.tabFocusModel:[[:space:]]*ClickToTabFocus' $CFG/init)" 1
# Reconfigure reads init again: the saved value stays
$H remote Reconfigure >/dev/null; sleep 0.4
I move $lx $ty; sleep 0.3
check "ClickToTabFocus: hovering does not switch" "$(field "$id" title)" "$right"
I click 1; sleep 0.3
check "a click does" "$(field "$id" title)" "$left"

$H stop >/dev/null 2>&1
check "no crash" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer|runtime error' /tmp/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all tab focus tests passed"
exit $fail
