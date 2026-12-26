#!/bin/sh
# kblayout.sh - keyboard layouts (#49): session.keyboard.layout se,us; the
# toolbar tool keyboardlayout shows the active one (left click the next,
# right the previous), the commands NextKeyboardLayout, PrevKeyboardLayout,
# SetKeyboardLayout <n or name>, an XKB option (grp:alt_shift_toggle)
# switching it, Reconfigure keeping it, layoutPerWindow. FBWL_TEST_KEYBOARD
# is a keyboard of the seat (headless has none); virtual keyboards keep
# their own keymap and layout.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
layout() { $H remote _input | awk -F'\t' '$1=="layout" { for (i=2;i<=NF;i++) if (index($i,"name=")==1) print substr($i,6) }'; }
kbgroup() { $H remote _input | awk -F'\t' -v n="$1" '$1=="keyboard" && $2=="name="n { for (i=3;i<=NF;i++) if (index($i,"group=")==1) print substr($i,7) }'; }
key() { for c in "$@"; do $H remote "_testkey $c press" >/dev/null; done; for c in "$@"; do $H remote "_testkey $c release" >/dev/null; done; sleep 0.3; }
wfield() { $H remote _windows | awk -F'\t' -v t="title=$1" -v f="$2" '{ok=0; v=""; for (i=1;i<=NF;i++) { if ($i==t) ok=1; if (index($i,f"=")==1) v=substr($i,length(f)+2) } if (ok) print v}'; }
clickwin() {
    g=$(wfield "$1" geom)
    x=$(echo "$g" | cut -d, -f1); y=$(echo "$g" | cut -d, -f2); w=$(echo "$g" | cut -d, -f3 | cut -dx -f1)
    I move $((x + w / 2)) $((y + 60)) click 1; sleep 0.3
}
CFG=/tmp/fbwl-kblayouttest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'Mod4 space :NextKeyboardLayout\n' > $CFG/keys
printf 'session.menuFile: %s/menu\nsession.keyFile: %s/keys\nsession.screen0.focusModel: ClickFocus\nsession.screen0.toolbar.tools: keyboardlayout, iconbar, clock\n' $CFG $CFG > $CFG/init
printf 'session.keyboard.layout: se,us\nsession.keyboard.options: grp:alt_shift_toggle\n' > $CFG/init-wayland
FBWL_TEST_KEYBOARD=1 FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5
check "se,us: the first, se, of 2" "$($H remote _input | grep '^layout' | cut -f2-)" "index=1	name=se	count=2"
check "the test keyboard has both" "$(kbgroup fbwl-test-keyboard)" 0

# the toolbar button: a left click its menu (the layouts by the keymap's
# names, the active one checked), a right click the toolbar menu
G=$($H remote _toolbar | tr '\t' '\n' | sed -n 's/^geom=//p'); TX=$(echo "$G" | cut -d, -f1); TY=$(echo "$G" | cut -d, -f2)
I move $((TX + 6)) $((TY + 8)) click 1; sleep 0.4
check "a left click on it: its menu" "$($H remote _menu)" open
check "the layouts by name" "$($H remote '_menuitem Swedish (SE)' | grep -c none)$($H remote '_menuitem English (US) (US)' | grep -c none)" 00
check "no switch yet" "$(layout)" se
I move $($H remote '_menuitem English (US) (US)') click 1; sleep 0.4
check "English (US) chosen: us" "$(layout)" us
check "on the keyboard too (group 1)" "$(kbgroup fbwl-test-keyboard)" 1
check "the menu closes" "$($H remote _menu)" closed
I move $((TX + 6)) $((TY + 8)) click 1; sleep 0.4
I move $($H remote '_menuitem Swedish (SE)') click 1; sleep 0.4
check "Swedish chosen: se" "$(layout)" se
I move $((TX + 6)) $((TY + 8)) click 3; sleep 0.4
check "a right click: the toolbar menu" "$($H remote '_menuitem Width Percent' | grep -c none) $(layout)" "0 se"
I key Escape; sleep 0.2

# the commands
$H remote NextKeyboardLayout >/dev/null; sleep 0.2
check "NextKeyboardLayout: us" "$(layout)" us
$H remote NextKeyboardLayout >/dev/null; sleep 0.2
check "and again: se (around)" "$(layout)" se
$H remote PrevKeyboardLayout >/dev/null; sleep 0.2
check "PrevKeyboardLayout: us" "$(layout)" us
$H remote "SetKeyboardLayout se" >/dev/null; sleep 0.2
check "SetKeyboardLayout se" "$(layout)" se
$H remote "SetKeyboardLayout 2" >/dev/null; sleep 0.2
check "SetKeyboardLayout 2: us" "$(layout)" us
$H remote "SetKeyboardLayout de" >/dev/null; sleep 0.2
check "SetKeyboardLayout de (not there): no change" "$(layout)" us

# a binding on the keyboard: Mod4 space (125, 57)
key 125 57
check "Mod4 space :NextKeyboardLayout on the keyboard: se" "$(layout)" se
# XKB's own switch: Alt+Shift (56, 42) with grp:alt_shift_toggle
key 56 42
check "Alt+Shift (grp:alt_shift_toggle): us, and the toolbar follows" "$(layout)" us
key 56 42
check "and back: se" "$(layout)" se

# Reconfigure: new keymaps, the layout stays
$H remote "SetKeyboardLayout us" >/dev/null; sleep 0.2
$H remote Reconfigure >/dev/null; sleep 0.5
check "Reconfigure keeps us" "$(layout) $(kbgroup fbwl-test-keyboard)" "us 1"

# a virtual keyboard (a program's: its own keymap) keeps its own layout
I wait 5000 & VP=$!; sleep 0.5
VK=$($H remote _input | awk -F'\t' '$1=="keyboard" && $3=="virtual=1" { print $2 }' | head -1 | cut -d= -f2-)
check "a virtual keyboard is there" "$([ -n "$VK" ] && echo yes)" yes
$H remote NextKeyboardLayout >/dev/null; sleep 0.2
check "switched: se on the keyboard" "$(layout) $(kbgroup fbwl-test-keyboard)" "se 0"
$H remote NextKeyboardLayout >/dev/null; sleep 0.2
check "a virtual keyboard: its own keymap, not switched" "$(kbgroup "$VK")" 0
check "the seat's layout: us" "$(layout)" us
kill $VP 2>/dev/null; wait $VP 2>/dev/null

# Add Layout (the XKB list, a layout with variants in a submenu: itself
# first), at most 4; Remove Layout; the active one stays
menu_open() { I move $((TX + 6)) $((TY + 8)) click 1; sleep 0.4; }
$H remote "SetKeyboardLayout us" >/dev/null; sleep 0.2
menu_open
I move $($H remote '_menuitem Add Layout') click 1; sleep 0.4
I move $($H remote '_menuitem German') click 1; sleep 0.4
I move $($H remote '_menuitem German') click 1; sleep 0.8
check "Add Layout > German > German: in init-wayland" "$(sed -n 's/^session.keyboard.layout:[[:space:]]*//p' $CFG/init-wayland)" "se,us,de"
check "three layouts, us still active" "$($H remote _input | grep '^layout' | cut -f2-)" "index=2	name=us	count=3"
menu_open
I move $($H remote '_menuitem Add Layout') click 1; sleep 0.4
I move $($H remote '_menuitem German') click 1; sleep 0.4
I move $($H remote '_menuitem German (no dead keys)') click 1; sleep 0.8
check "a variant: de with nodeadkeys" "$(sed -n 's/^session.keyboard.\(layout\|variant\):[[:space:]]*/\1=/p' $CFG/init-wayland | tr '\n' ' ')" \
    "layout=se,us,de,de variant=,,,nodeadkeys "
check "both: de and de(nodeadkeys)" "$($H remote _input | grep '^layout' | cut -f2-)" "index=2	name=us	count=4"
menu_open
check "4 layouts: no more" "$($H remote '_menuitem Add Layout: at most 4' | grep -c none)" 0
I move $($H remote '_menuitem Remove Layout') click 1; sleep 0.4
I move $($H remote '_menuitem Swedish (SE)') click 1; sleep 0.8
check "Remove Layout > Swedish: gone" "$(sed -n 's/^session.keyboard.layout:[[:space:]]*//p' $CFG/init-wayland)" "us,de,de"
check "us still active (now the first)" "$($H remote _input | grep '^layout' | cut -f2-)" "index=1	name=us	count=3"
# back to se,us for the rest
printf 'session.keyboard.layout: se,us\nsession.keyboard.variant:\nsession.keyboard.options: grp:alt_shift_toggle\n' > $CFG/init-wayland
$H remote Reconfigure >/dev/null; sleep 0.5
$H remote "SetKeyboardLayout se" >/dev/null; sleep 0.2

# layoutPerWindow: each window its own, from the button's menu
I move $((TX + 6)) $((TY + 8)) click 1; sleep 0.4
I move $($H remote '_menuitem Each window') click 1; sleep 0.4
check "Each window its own layout: in init-wayland" "$(sed -n 's/^session.keyboard.layoutPerWindow:[[:space:]]*//p' $CFG/init-wayland)" true
I key Escape; sleep 0.2
$H remote "SetKeyboardLayout se" >/dev/null; sleep 0.2
. /tmp/fbwl-headless.env
WAYLAND_DISPLAY=$WAYLAND_DISPLAY CSD_TITLE=one ./$B/tests/csd-client 60 0 & C1=$!
sleep 0.6; $H remote "MoveTo 20 20" >/dev/null
$H remote "SetKeyboardLayout us" >/dev/null; sleep 0.2
WAYLAND_DISPLAY=$WAYLAND_DISPLAY CSD_TITLE=two ./$B/tests/csd-client 60 0 & C2=$!
sleep 0.6; $H remote "MoveTo 500 300" >/dev/null; sleep 0.2
check "a new window: the layout it opened with (us)" "$(layout)" us
$H remote "SetKeyboardLayout se" >/dev/null; sleep 0.2
clickwin one
check "window one focused: its us again" "$(layout)" us
clickwin two
check "window two: its se" "$(layout)" se
clickwin one
check "one again: us" "$(layout)" us
kill $C1 $C2 2>/dev/null; wait $C1 $C2 2>/dev/null

$H stop >/dev/null 2>&1
[ $fail = 0 ] && echo "all keyboard layout tests passed"
exit $fail
