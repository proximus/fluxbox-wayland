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
. tests/lib/wait.sh
. tests/lib/fbwl.sh
focused_title() { W | awk -F'\t' '$3=="focused=1" { for (i=1;i<=NF;i++) if (index($i,"title=")==1) print substr($i,7) }'; }
# every tab has drawn at the size it was sent (input is done when fbwl-input
# returns: a tab switched then)
configuring() { W | tr '\t' '\n' | sed -n 's/^configuring=//p' | awk '{ n += $1 } END { print n + 0 }'; }
drawn() { wait_for 0 configuring >/dev/null; }
CFG=/tmp/fbwl-tabfocustest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.screen0.tabFocusModel: SloppyTabFocus\nsession.screen0.focusModel: ClickFocus\n' $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true

$H run "foot -T tabA"; wait_for tabA focused_title >/dev/null
$H run "foot -T tabB"; wait_for tabB focused_title >/dev/null
$H remote "Attach (title=tabA|tabB)" >/dev/null; drawn   # one group in tabB's window (focused last)
id=$(idof tabB)
check "one window with two tabs" "$(field "$id" tabs)" 2
g=$(field "$id" geom)
x=$(echo "$g" | cut -d, -f1); y=$(echo "$g" | cut -d, -f2); w=$(echo "$g" | cut -d, -f3 | cut -dx -f1)
# the two tabs share the titlebar label: one on the left half, one on the right
ty=$((y + 8)); lx=$((x + w * 3 / 10)); rx=$((x + w * 7 / 10))
I move $lx $ty; drawn; left=$(field "$id" title)
I move $rx $ty; drawn; right=$(field "$id" title)
check "hovering the other tab switches to it" "$(echo "$left $right" | tr ' ' '\n' | sort | tr '\n' ' ')" "tabA tabB "
I move $lx $ty; drawn
check "and back" "$(field "$id" title)" "$left"
check "no click needed: the window stays focused" "$(field "$id" focused)" 1

# an unfocused window: its tab switches, it does not get the focus
$H run "foot -T other"; wait_for other focused_title >/dev/null; drawn
$H remote "MoveTo 600 400" >/dev/null
o=$(idof other)
check "another window has the focus" "$(field "$o" focused)" 1
I move $rx $ty; drawn
check "hovering a tab of an unfocused window switches it" "$(field "$id" title)" "$right"
check "and leaves the focus where it was (ClickFocus)" "$(field "$o" focused)" 1

# ClickToTabFocus: hovering does nothing
reloaded $H remote "SetResourceValue session.screen0.tabFocusModel ClickToTabFocus" >/dev/null
check "SetResourceValue saves it in init" "$(grep -c '^session.screen0.tabFocusModel:[[:space:]]*ClickToTabFocus' $CFG/init)" 1
# Reconfigure reads init again: the saved value stays
reconfigure
I move $lx $ty; drawn
check "ClickToTabFocus: hovering does not switch" "$(field "$id" title)" "$right"
I click 1; drawn
check "a click does" "$(field "$id" title)" "$left"

running() { pgrep -f 'build[^ ]*/fluxbox-wayland -d' >/dev/null && echo running || echo exited; }
$H stop >/dev/null 2>&1; wait_for exited running >/dev/null
check "no crash" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer|runtime error' /tmp/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all tab focus tests passed"
exit $fail
