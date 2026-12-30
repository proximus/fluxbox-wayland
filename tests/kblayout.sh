#!/bin/sh
# kblayout.sh - keyboard layouts (#49): session.keyboard.layout se,us; the
# toolbar tool keyboardlayout shows the active one (left click the next,
# right the previous), the commands NextKeyboardLayout, PrevKeyboardLayout,
# SetKeyboardLayout <n or name>, an XKB option (grp:alt_shift_toggle)
# switching it, Reconfigure keeping it, layoutPerWindow. FBWL_TEST_KEYBOARD
# is a keyboard of the seat (headless has none); virtual keyboards keep
# their own keymap and layout.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
layout() { $H remote _input | awk -F'\t' '$1=="layout" { for (i=2;i<=NF;i++) if (index($i,"name=")==1) print substr($i,6) }'; }
kbgroup() { $H remote _input | awk -F'\t' -v n="$1" '$1=="keyboard" && $2=="name="n { for (i=3;i<=NF;i++) if (index($i,"group=")==1) print substr($i,7) }'; }
# the test keyboard's keys (handled when the remote command returns)
key() { for c in "$@"; do $H remote "_testkey $c press" >/dev/null; done; for c in "$@"; do $H remote "_testkey $c release" >/dev/null; done; }
wfield() { $H remote _windows | awk -F'\t' -v t="title=$1" -v f="$2" '{ok=0; v=""; for (i=1;i<=NF;i++) { if ($i==t) ok=1; if (index($i,f"=")==1) v=substr($i,length(f)+2) } if (ok) print v}'; }
# gap: longer than session.doubleClickInterval (250 ms) after a click of
# the same button, so the next press is not taken for a double click
gap() { sleep 0.3; }
focused() { $H remote _windows | awk -F'\t' '$3=="focused=1" { for (i=1;i<=NF;i++) if (index($i,"title=")==1) print substr($i,7) }'; }
# click the middle of the window with that title: it gets the focus
clickwin() {
    g=$(wfield "$1" geom)
    x=$(echo "$g" | cut -d, -f1); y=$(echo "$g" | cut -d, -f2); w=$(echo "$g" | cut -d, -f3 | cut -dx -f1)
    gap; I move $((x + w / 2)) $((y + 60)) click 1
    wait_for "$1" focused >/dev/null
}
menu() { $H remote _menu; }
# 0 when the open menus have an item whose label starts with $1
no_item() { $H remote "_menuitem $1" | grep -c none; }
# click a menu item once it is there (a submenu opens after its click)
click_item() { wait_for 0 no_item "$1" >/dev/null; gap; I move $($H remote "_menuitem $1") click 1; }
layout_line() { $H remote _input | grep '^layout' | cut -f2-; }
init_wayland() { sed -n "s/^session.keyboard.$1:[[:space:]]*//p" $CFG/init-wayland; }
CFG=$FBWL_RUN/fbwl-kblayouttest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'Mod4 space :NextKeyboardLayout\n' > $CFG/keys
printf 'session.menuFile: %s/menu\nsession.keyFile: %s/keys\nsession.screen0.focusModel: ClickFocus\nsession.screen0.toolbar.tools: keyboardlayout, iconbar, clock\n' $CFG $CFG > $CFG/init
printf 'session.keyboard.layout: se,us\nsession.keyboard.options: grp:alt_shift_toggle\n' > $CFG/init-wayland
FBWL_TEST_KEYBOARD=1 FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
check "se,us: the first, se, of 2" "$(wait_for "index=1	name=se	count=2" layout_line)" "index=1	name=se	count=2"
check "the test keyboard has both" "$(kbgroup fbwl-test-keyboard)" 0

# the toolbar button: a left click its menu (the layouts by the keymap's
# names, the active one checked), a right click the toolbar menu
G=$($H remote _toolbar | tr '\t' '\n' | sed -n 's/^geom=//p'); TX=$(echo "$G" | cut -d, -f1); TY=$(echo "$G" | cut -d, -f2)
two_items() { echo "$(no_item 'Swedish (SE)')$(no_item 'English (US) (US)')"; }
I move $((TX + 6)) $((TY + 8)) click 1
check "a left click on it: its menu" "$(wait_for open menu)" open
check "the layouts by name" "$(wait_for 00 two_items)" 00
check "no switch yet" "$(layout)" se
click_item 'English (US) (US)'
check "English (US) chosen: us" "$(wait_for us layout)" us
check "on the keyboard too (group 1)" "$(wait_for 1 kbgroup fbwl-test-keyboard)" 1
check "the menu closes" "$(wait_for closed menu)" closed
gap; I move $((TX + 6)) $((TY + 8)) click 1; wait_for open menu >/dev/null
click_item 'Swedish (SE)'
check "Swedish chosen: se" "$(wait_for se layout)" se
item_layout() { echo "$(no_item 'Width Percent') $(layout)"; }
I move $((TX + 6)) $((TY + 8)) click 3
check "a right click: the toolbar menu" "$(wait_for "0 se" item_layout)" "0 se"
I key Escape; wait_for closed menu >/dev/null

# the commands (handled when the remote command returns)
$H remote NextKeyboardLayout >/dev/null
check "NextKeyboardLayout: us" "$(layout)" us
$H remote NextKeyboardLayout >/dev/null
check "and again: se (around)" "$(layout)" se
$H remote PrevKeyboardLayout >/dev/null
check "PrevKeyboardLayout: us" "$(layout)" us
$H remote "SetKeyboardLayout se" >/dev/null
check "SetKeyboardLayout se" "$(layout)" se
$H remote "SetKeyboardLayout 2" >/dev/null
check "SetKeyboardLayout 2: us" "$(layout)" us
$H remote "SetKeyboardLayout de" >/dev/null
check "SetKeyboardLayout de (not there): no change" "$(layout)" us

# a binding on the keyboard: Mod4 space (125, 57)
key 125 57
check "Mod4 space :NextKeyboardLayout on the keyboard: se" "$(wait_for se layout)" se
# XKB's own switch: Alt+Shift (56, 42) with grp:alt_shift_toggle
key 56 42
check "Alt+Shift (grp:alt_shift_toggle): us, and the toolbar follows" "$(wait_for us layout)" us
key 56 42
check "and back: se" "$(wait_for se layout)" se

# Reconfigure: new keymaps, the layout stays
layout_group() { echo "$(layout) $(kbgroup fbwl-test-keyboard)"; }
$H remote "SetKeyboardLayout us" >/dev/null
reconfigure
check "Reconfigure keeps us" "$(wait_for "us 1" layout_group)" "us 1"

# a virtual keyboard (a program's: its own keymap) keeps its own layout
I wait 5000 & VP=$!
wait_for 1 virtual_keyboards >/dev/null
VK=$($H remote _input | awk -F'\t' '$1=="keyboard" && $3=="virtual=1" { print $2 }' | head -1 | cut -d= -f2-)
check "a virtual keyboard is there" "$([ -n "$VK" ] && echo yes)" yes
$H remote NextKeyboardLayout >/dev/null
check "switched: se on the keyboard" "$(wait_for "se 0" layout_group)" "se 0"
$H remote NextKeyboardLayout >/dev/null
check "a virtual keyboard: its own keymap, not switched" "$(kbgroup "$VK")" 0
check "the seat's layout: us" "$(layout)" us
kill $VP 2>/dev/null; wait $VP 2>/dev/null

# Add Layout (the XKB list, a layout with variants in a submenu: itself
# first), at most 4; Remove Layout; the active one stays
menu_open() { gap; I move $((TX + 6)) $((TY + 8)) click 1; wait_for open menu >/dev/null; }
layout_variant() { sed -n 's/^session.keyboard.\(layout\|variant\):[[:space:]]*/\1=/p' $CFG/init-wayland | tr '\n' ' '; }
$H remote "SetKeyboardLayout us" >/dev/null
menu_open
click_item 'Add Layout'
click_item German
click_item German
check "Add Layout > German > German: in init-wayland" "$(wait_for se,us,de init_wayland layout)" "se,us,de"
check "three layouts, us still active" "$(wait_for "index=2	name=us	count=3" layout_line)" "index=2	name=us	count=3"
menu_open
click_item 'Add Layout'
click_item German
click_item 'German (no dead keys)'
check "a variant: de with nodeadkeys" "$(wait_for "layout=se,us,de,de variant=,,,nodeadkeys " layout_variant)" \
    "layout=se,us,de,de variant=,,,nodeadkeys "
check "both: de and de(nodeadkeys)" "$(wait_for "index=2	name=us	count=4" layout_line)" "index=2	name=us	count=4"
menu_open
check "4 layouts: no more" "$(wait_for 0 no_item 'Add Layout: at most 4')" 0
click_item 'Remove Layout'
click_item 'Swedish (SE)'
check "Remove Layout > Swedish: gone" "$(wait_for us,de,de init_wayland layout)" "us,de,de"
check "us still active (now the first)" "$(wait_for "index=1	name=us	count=3" layout_line)" "index=1	name=us	count=3"
# back to se,us for the rest
printf 'session.keyboard.layout: se,us\nsession.keyboard.variant:\nsession.keyboard.options: grp:alt_shift_toggle\n' > $CFG/init-wayland
reconfigure
$H remote "SetKeyboardLayout se" >/dev/null

# layoutPerWindow: each window its own, from the button's menu
menu_open
click_item 'Each window'
check "Each window its own layout: in init-wayland" "$(wait_for true init_wayland layoutPerWindow)" true
I key Escape; wait_for closed menu >/dev/null
$H remote "SetKeyboardLayout se" >/dev/null
. $FBWL_RUN/fbwl-headless.env
WAYLAND_DISPLAY=$WAYLAND_DISPLAY CSD_TITLE=one ./$B/tests/csd-client 60 0 & C1=$!
wait_for one focused >/dev/null; $H remote "MoveTo 20 20" >/dev/null
$H remote "SetKeyboardLayout us" >/dev/null
WAYLAND_DISPLAY=$WAYLAND_DISPLAY CSD_TITLE=two ./$B/tests/csd-client 60 0 & C2=$!
wait_for two focused >/dev/null; $H remote "MoveTo 500 300" >/dev/null
check "a new window: the layout it opened with (us)" "$(wait_for us layout)" us
$H remote "SetKeyboardLayout se" >/dev/null
clickwin one
check "window one focused: its us again" "$(wait_for us layout)" us
clickwin two
check "window two: its se" "$(wait_for se layout)" se
clickwin one
check "one again: us" "$(wait_for us layout)" us
kill $C1 $C2 2>/dev/null; wait $C1 $C2 2>/dev/null

$H stop >/dev/null 2>&1
[ $fail = 0 ] && echo "all keyboard layout tests passed"
exit $fail
