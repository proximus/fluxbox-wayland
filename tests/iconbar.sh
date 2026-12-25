#!/bin/sh
# iconbar.sh - session.screen0.iconbar.mode options like fluxbox':
# {static} keeps the order the windows were made in, otherwise the focus
# order; {groups} a button per tab group, otherwise one per tab (a click on
# it shows that tab); iconbar.iconifiedPattern around minimized titles;
# iconbar.alignment RelativeSmart (widths after the titles' lengths).
cd "$(dirname "$0")/.."
H=scripts/headless.sh
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
titles() { $H remote _iconbar | cut -f1 | tr '\n' '|'; }
focusedbtn() { $H remote _iconbar | awk -F'\t' '$2=="focused=1" {print $1}'; }
field() { $H remote _iconbar | awk -F'\t' -v t="$1" -v f="$2" '$1==t { for (i=2;i<=NF;i++) if (index($i, f"=")==1) print substr($i, length(f)+2) }'; }
# click the middle of the button with that title
clickbtn() {
    x=$(field "$1" x); w=$(field "$1" w)
    y=$($H remote _toolbar | tr '\t' '\n' | sed -n 's/^geom=//p' | cut -d, -f2)
    I move $((x + w / 2)) $((y + 8)) click 1; sleep 0.4
}
mode() { $H remote "SetResourceValue session.screen0.iconbar.mode $1" >/dev/null; sleep 0.5; }
CFG=/tmp/fbwl-iconbartest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.screen0.iconbar.mode: {static groups} (workspace)\nsession.screen0.toolbar.tools: workspacename, iconbar, clock\n' $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5

$H run "foot -T aa"; sleep 1.2
$H run "foot -T bb"; sleep 1.2
$H run "foot -T cc"; sleep 1.2

# --- {static groups}: the order the windows were made in
check "{static groups}: in the order they were made" "$(titles)" "aa|bb|cc|"
clickbtn aa
check "a click focuses" "$(focusedbtn)" aa
check "and the order stays" "$(titles)" "aa|bb|cc|"

# --- {groups} without static: the focus order, most recent first
mode "{groups} (workspace)"
check "{groups}: the focus order" "$(titles)" "aa|cc|bb|"
clickbtn bb
check "after focusing bb it comes first" "$(titles)" "bb|aa|cc|"

# --- tabs: one button per group, or per tab without {groups}
mode "{static groups} (workspace)"
clickbtn cc
$H remote "Attach (title=bb|cc)" >/dev/null; sleep 0.5   # one group in cc's window (focused last)
check "{groups}: a tab group has one button" "$($H remote _iconbar | wc -l | tr -d ' ')" 2
mode "{static} (workspace)"
# a window's buttons in the order of its tabs (the group: cc, then bb that joined it)
tabsof() { $H remote _windows | awk -F'\t' '{ for (i=1;i<=NF;i++) if (index($i,"tabtitles=")==1 && index($i,"|")) print substr($i,11) }'; }
check "{static}: a button per tab, in the order of the tabs" "$(titles)" "aa|$(tabsof)|"
check "the group: cc's window, bb joined it" "$(tabsof)" "cc|bb"
# the tabs rearranged: the buttons follow (the group is focused, cc its
# active tab: one place right; a click on its button would minimize it)
$H remote MoveTabRight >/dev/null; sleep 0.4
check "a tab moved: its button moves too" "$(titles)" "aa|bb|cc|"
$H remote MoveTabLeft >/dev/null; sleep 0.4
# the group's tab that is not shown (no window line has its title)
inactive=bb
[ "$($H remote _windows | grep -c 'title=bb')" = 1 ] && inactive=cc
clickbtn "$inactive"
check "a click on an inactive tab's button shows that tab" "$($H remote _windows | grep -c "title=$inactive")" 1
check "and its button is the focused one" "$(focusedbtn)" "$inactive"

# --- iconifiedPattern
mode "{static groups} (workspace)"
clickbtn aa
$H remote Minimize >/dev/null; sleep 0.4
check "a minimized window: ( title ) by default" "$(field '( aa )' min)" 1
$H remote "SetResourceValue session.screen0.iconbar.iconifiedPattern [%t]" >/dev/null; sleep 0.5
check "iconifiedPattern [%t]" "$(field '[aa]' min)" 1
clickbtn "[aa]"
check "a click brings it back" "$(field aa min)" 0

# --- alignment: Relative (equal widths) and RelativeSmart (by the titles)
$H remote "SetTitle x" >/dev/null; sleep 0.3          # aa is focused: a short title
$H remote "SetResourceValue session.screen0.iconbar.alignment Relative" >/dev/null; sleep 0.5
w1=$(field x w); w2=$($H remote _iconbar | sed -n 2p | tr '\t' '\n' | sed -n 's/^w=//p')
check "Relative: equal widths" "$([ $((w1 - w2)) -ge -1 ] && [ $((w1 - w2)) -le 1 ] && echo yes || echo "no ($w1 $w2)")" yes
$H remote "SetTitle a rather long title for this window to need more space" >/dev/null; sleep 0.3
$H remote "SetResourceValue session.screen0.iconbar.alignment RelativeSmart" >/dev/null; sleep 0.5
long=$(field "a rather long title for this window to need more space" w)
short=$($H remote _iconbar | sed -n 2p | tr '\t' '\n' | sed -n 's/^w=//p')
check "RelativeSmart: the long title gets the wider button" "$([ "${long:-0}" -gt "${short:-0}" ] && echo yes || echo "no ($long $short)")" yes
total=$($H remote _iconbar | awk -F'\t' '{ for (i=2;i<=NF;i++) if (index($i,"w=")==1) s+=substr($i,3) } END {print s}')
check "and the buttons fill the iconbar like with Relative" "$total" "$((w1 + w2))"

$H stop >/dev/null 2>&1
check "no crash" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer|runtime error' /tmp/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all iconbar tests passed"
exit $fail
