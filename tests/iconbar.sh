#!/bin/sh
# iconbar.sh - session.screen0.iconbar.mode options like fluxbox':
# {static} keeps the order the windows were made in, otherwise the focus
# order; {groups} a button per tab group, otherwise one per tab (a click on
# it shows that tab); iconbar.iconifiedPattern around minimized titles;
# iconbar.alignment RelativeSmart (widths after the titles' lengths). The
# buttons follow the windows also between two drawings of the toolbar.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
titles() { $H remote _iconbar | cut -f1 | tr '\n' '|'; }
focusedbtn() { $H remote _iconbar | awk -F'\t' '$2=="focused=1" {print $1}'; }
field() { $H remote _iconbar | awk -F'\t' -v t="$1" -v f="$2" '$1==t { for (i=2;i<=NF;i++) if (index($i, f"=")==1) print substr($i, length(f)+2) }'; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
# gap: longer than session.doubleClickInterval (250 ms) after a click of
# the same button, so the next press is not taken for a double click
gap() { sleep 0.3; }
# click the middle of the button with that title (done when fbwl-input
# returns: it waits for the compositor)
clickbtn() {
    x=$(field "$1" x); w=$(field "$1" w)
    y=$($H remote _toolbar | tr '\t' '\n' | sed -n 's/^geom=//p' | cut -d, -f2)
    gap; I move $((x + w / 2)) $((y + 8)) click 1
}
# SetResourceValue reconfigures: wait until that is done
setting() { reloaded $H remote "SetResourceValue session.screen0.$1 $2" >/dev/null; }
mode() { setting iconbar.mode "$1"; }
CFG=$FBWL_RUN/fbwl-iconbartest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.screen0.iconbar.mode: {static groups} (workspace)\nsession.screen0.toolbar.tools: workspacename, iconbar, clock\n' $CFG > $CFG/init
# a monitor that shows 2 pictures a second: the toolbar is drawn at most
# that often, the buttons are what a click and _iconbar find in between
# (a window that was gone in them: a crash)
printf 'session.screen0.output.HEADLESS-1.mode: 1280x720@2\n' > $CFG/init-wayland
# the focus traced: a test that fails has in its log what the clicks hit
FBWL_TRACE=focus FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true

$H run "foot -T aa"; wait_for aa focused_title >/dev/null
# before the toolbar's first picture (it comes with the monitor's first
# frame, 0.5 s here): a click finds the toolbar all the same (where it
# takes the pointer is laid out with it, not drawn). The focused window's
# button: it is minimized. When the picture came meanwhile (a slow
# machine), not this case: skipped.
tbdraws() { $H remote _toolbar | tr '\t' '\n' | sed -n 's/^draws=//p'; }
d0=$(tbdraws)
x=$(field aa x); w=$(field aa w)
y=$($H remote _toolbar | tr '\t' '\n' | sed -n 's/^geom=//p' | cut -d, -f2)
I move $((x + w / 2)) $((y + 8)) click 1
if [ "$d0" = 0 ] && [ "$(tbdraws)" = 0 ]; then
    check "before the toolbar's first picture: a click on a button (minimized)" "$(field "( aa )" min)" 1
else
    echo "skip the toolbar was drawn before the click (draws $d0, $(tbdraws))"
fi
$H remote "Deiconify all" >/dev/null; wait_for aa focused_title >/dev/null
$H run "foot -T bb"; wait_for bb focused_title >/dev/null
$H run "foot -T cc"; wait_for cc focused_title >/dev/null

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
$H remote "Attach (title=bb|cc)" >/dev/null   # one group in cc's window (focused last)
check "{groups}: a tab group has one button" "$($H remote _iconbar | wc -l | tr -d ' ')" 2
mode "{static} (workspace)"
# a window's buttons in the order of its tabs (the group: cc, then bb that joined it)
tabsof() { $H remote _windows | awk -F'\t' '{ for (i=1;i<=NF;i++) if (index($i,"tabtitles=")==1 && index($i,"|")) print substr($i,11) }'; }
check "{static}: a button per tab, in the order of the tabs" "$(titles)" "aa|$(tabsof)|"
check "the group: cc's window, bb joined it" "$(tabsof)" "cc|bb"
# the tabs rearranged: the buttons follow (the group is focused, cc its
# active tab: one place right; a click on its button would minimize it)
$H remote MoveTabRight >/dev/null
check "a tab moved: its button moves too" "$(titles)" "aa|bb|cc|"
$H remote MoveTabLeft >/dev/null
# the group's tab that is not shown (no window line has its title)
inactive=bb
[ "$($H remote _windows | grep -c 'title=bb')" = 1 ] && inactive=cc
clickbtn "$inactive"
check "a click on an inactive tab's button shows that tab" "$($H remote _windows | grep -c "title=$inactive")" 1
check "and its button is the focused one" "$(focusedbtn)" "$inactive"

# --- iconifiedPattern
mode "{static groups} (workspace)"
clickbtn aa
$H remote Minimize >/dev/null
check "a minimized window: ( title ) by default" "$(field '( aa )' min)" 1
setting iconbar.iconifiedPattern "[%t]"
check "iconifiedPattern [%t]" "$(field '[aa]' min)" 1
clickbtn "[aa]"
check "a click brings it back" "$(field aa min)" 0

# --- alignment: Relative (equal widths) and RelativeSmart (by the titles)
$H remote "SetTitle x" >/dev/null          # aa is focused: a short title
setting iconbar.alignment Relative
w1=$(field x w); w2=$($H remote _iconbar | sed -n 2p | tr '\t' '\n' | sed -n 's/^w=//p')
check "Relative: equal widths" "$([ $((w1 - w2)) -ge -1 ] && [ $((w1 - w2)) -le 1 ] && echo yes || echo "no ($w1 $w2)")" yes
$H remote "SetTitle a rather long title for this window to need more space" >/dev/null
setting iconbar.alignment RelativeSmart
long=$(field "a rather long title for this window to need more space" w)
short=$($H remote _iconbar | sed -n 2p | tr '\t' '\n' | sed -n 's/^w=//p')
check "RelativeSmart: the long title gets the wider button" "$([ "${long:-0}" -gt "${short:-0}" ] && echo yes || echo "no ($long $short)")" yes
total=$($H remote _iconbar | awk -F'\t' '{ for (i=2;i<=NF;i++) if (index($i,"w=")==1) s+=substr($i,3) } END {print s}')
check "and the buttons fill the iconbar like with Relative" "$total" "$((w1 + w2))"

stopped
check "no crash" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer|runtime error' $FBWL_RUN/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all iconbar tests passed"
exit $fail
