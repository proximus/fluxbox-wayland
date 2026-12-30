#!/bin/sh
# tray.sh - the system tray (StatusNotifierItem + dbusmenu) in the toolbar's
# systemtray tool, on a private D-Bus session bus: an item appears with its
# icon, left/middle click and the wheel reach the application, the right
# click shows its dbusmenu as a fluxbox menu (submenu, check mark, hidden and
# disabled entries) and a menu entry reaches the application; an item
# without Activate (AppIndicator) shows its menu on the left click; Passive
# items are hidden; an item that exits goes away.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
if [ -z "$FBWL_PRIVATE_BUS" ]; then
    command -v dbus-run-session >/dev/null || { echo "skip dbus-run-session missing"; exit 0; }
    exec env FBWL_PRIVATE_BUS=1 dbus-run-session -- sh "$0" "$@"
fi
H=scripts/headless.sh
B=${BUILD:-build}
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
CFG=$FBWL_RUN/fbwl-traytest
rm -rf $CFG; mkdir -p $CFG
printf 'session.keyFile: %s/keys\nsession.screen0.toolbar.tools: workspacename, iconbar, systemtray, clock\n' $CFG > $CFG/init
# the items talk to the compositor over D-Bus: what they register, what
# they are asked, the menus they give are waited for
watcher() { busctl --user call org.kde.StatusNotifierWatcher /StatusNotifierWatcher org.freedesktop.DBus.Properties Get ss org.kde.StatusNotifierWatcher IsStatusNotifierHostRegistered 2>&1; }
icons() { $H remote _trayicons | wc -l | tr -d ' '; }
logged() { grep -c "$2" "$1"; }
menu() { $H remote _menu; }
# gap: longer than session.doubleClickInterval (250 ms) after a click of
# the same button, so the next press is not taken for a double click
gap() { sleep 0.3; }
TRAY=1 FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
check "the compositor is the StatusNotifierWatcher" "$(wait_for "v b true" watcher)" "v b true"

ready1() { $H remote _tray | grep -c 'id=fbwltest.*icon=(pixmap).*menu=/MenuBar.*ready=1'; }
./$B/tests/sni-item 30 > $CFG/item1.log 2>&1 & S1=$!
check "the item is registered and read" "$(wait_for 1 ready1)" 1
wait_for 1 icons >/dev/null
ICON=$($H remote _trayicons | head -1 | cut -f2)
check "it has an icon in the toolbar" "$([ -n "$ICON" ] && echo yes || echo no)" yes
X=${ICON%%,*}; R=${ICON#*,}; Y=${R%%,*}; S=${ICON##*,}; W=${S%x*}
CX=$((X + W / 2)); CY=$((Y + W / 2))

I move $CX $CY \; click 1
check "left click: Activate with the pointer position" "$(wait_for 1 logged $CFG/item1.log "^Activate $CX $CY")" 1
I move $CX $CY \; click 2
check "middle click: SecondaryActivate" "$(wait_for 1 logged $CFG/item1.log '^SecondaryActivate')" 1
I move $CX $CY \; scroll 1
check "the wheel: Scroll (down = -120, like KDE)" "$(wait_for 1 logged $CFG/item1.log '^Scroll -120 vertical')" 1

traymenu() { $H remote _traymenu; }
I move $CX $CY \; click 3
check "right click: its menu" "$(wait_for open menu)" open
# (the item has separators at the top and end and two around a hidden entry)
want='First
--
Toggle [x]
More/
  Inner
--
Disabled (disabled)'
check "the dbusmenu as a fluxbox menu (labels, separators like GTK, check mark, submenu, hidden, disabled)" \
      "$(wait_for "$want" traymenu)" "$want"
check "AboutToShow before" "$(logged $CFG/item1.log '^AboutToShow 0')" 1
I key m \; key Right \; key Return      # More > Inner
check "a menu entry reaches the application" "$(wait_for 1 logged $CFG/item1.log '^Event 5 clicked')" 1
check "and closes the menu" "$(menu)" closed

# an AppIndicator: no Activate, the left click shows the menu
./$B/tests/sni-item 30 --no-activate > $CFG/item2.log 2>&1 & S2=$!
check "two items" "$(wait_for 2 icons)" 2
ICON2=$($H remote _trayicons | sed -n 2p | cut -f2)
X2=${ICON2%%,*}; R2=${ICON2#*,}; Y2=${R2%%,*}
gap; I move $((X2 + W / 2)) $((Y2 + W / 2)) \; click 1
check "no Activate: the left click shows its menu" "$(wait_for open menu)" open
I key Escape; wait_for closed menu >/dev/null

# Activate failing because the application was too slow to answer (a
# timeout, like Flameshot without a screenshot portal): it got the click,
# no menu; another error (it has no Activate of its own): its menu
log_lines() { grep -c "$1" $FBWL_RUN/fbwl-headless.log; }
kill $S2 2>/dev/null; wait_for 1 icons >/dev/null
./$B/tests/sni-item 30 --activate-error org.freedesktop.DBus.Error.NoReply > $CFG/item2.log 2>&1 & S2=$!
wait_for 2 icons >/dev/null
gap; I move $((X2 + W / 2)) $((Y2 + W / 2)) \; click 1
check "Activate timed out: it got the click" "$(wait_for 1 logged $CFG/item2.log '^Activate')" 1
# the compositor's decision on the answer: then no menu came
wait_for 1 log_lines 'tray: activating .*NoReply: no menu' >/dev/null
check "and no menu" "$(menu)" closed
kill $S2 2>/dev/null; wait_for 1 icons >/dev/null
./$B/tests/sni-item 30 --activate-error org.freedesktop.DBus.Error.UnknownMethod > $CFG/item2.log 2>&1 & S2=$!
wait_for 2 icons >/dev/null
gap; I move $((X2 + W / 2)) $((Y2 + W / 2)) \; click 1
check "Activate unknown: its menu" "$(wait_for open menu)" open
I key Escape; wait_for closed menu >/dev/null

# Passive items are not shown: what is shown is decided when it is known
passive() { $H remote _tray | grep -c 'status=Passive'; }
./$B/tests/sni-item 30 --status Passive > $CFG/item3.log 2>&1 & S3=$!
check "a Passive item is known" "$(wait_for 1 passive)" 1
check "but not shown" "$(icons)" 2

# an item that exits goes away
KEY1=$(head -1 $CFG/item1.log | sed 's/registered //')
known1() { $H remote _tray | grep -c "$KEY1"; }
kill $S1
check "an item that exits goes away" "$(wait_for 0 known1)" 0
check "and its icon" "$(wait_for 1 icons)" 1
kill $S2 $S3 2>/dev/null
items() { $H remote _tray | grep -c .; }
wait_for 0 items >/dev/null

# systray.pinLeft / pinRight: those first / last, by Id, in the order given
./$B/tests/sni-item 30 --id alpha > $CFG/item4.log 2>&1 & S4=$!
wait_for 1 icons >/dev/null
./$B/tests/sni-item 30 --id beta > $CFG/item5.log 2>&1 & S5=$!
wait_for 2 icons >/dev/null
./$B/tests/sni-item 30 --id gamma > $CFG/item6.log 2>&1 & S6=$!
wait_for 3 icons >/dev/null
order() { $H remote _trayicons | cut -f3 | tr '\n' ' '; }
check "the order they came in" "$(order)" "alpha beta gamma "
$H remote "SetResourceValue session.screen0.systray.pinLeft gamma" >/dev/null
$H remote "SetResourceValue session.screen0.systray.pinRight Alpha" >/dev/null
check "pinLeft gamma, pinRight Alpha (any case)" "$(wait_for "gamma beta alpha " order)" "gamma beta alpha "
$H remote "SetResourceValue session.screen0.systray.pinLeft beta, gamma" >/dev/null
check "pinLeft beta, gamma: in that order" "$(wait_for "beta gamma alpha " order)" "beta gamma alpha "
# a pinned program that is not running (blueman not installed): nothing
# changes for it, the others are pinned as given; once it comes it is first
$H remote "SetResourceValue session.screen0.systray.pinLeft delta, gamma" >/dev/null
check "pinLeft delta (not running), gamma: gamma first, no gap" "$(wait_for "gamma beta alpha " order)" "gamma beta alpha "
./$B/tests/sni-item 30 --id delta > $CFG/item7.log 2>&1 & S7=$!
check "delta starts: it is first" "$(wait_for "delta gamma beta alpha " order)" "delta gamma beta alpha "
kill $S7 2>/dev/null
kill $S4 $S5 $S6 2>/dev/null
wait_for 0 items >/dev/null
$H remote Exit >/dev/null; wait_for ended $H running >/dev/null
check "a clean exit with tray items" "$(grep -cE 'Assertion|Aborted|Segmentation|ERROR: AddressSanitizer|runtime error' $FBWL_RUN/fbwl-headless.log)" 0
$H stop
exit $fail
