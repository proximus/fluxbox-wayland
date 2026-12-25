#!/bin/sh
# tray.sh - the system tray (StatusNotifierItem + dbusmenu) in the toolbar's
# systemtray tool, on a private D-Bus session bus: an item appears with its
# icon, left/middle click and the wheel reach the application, the right
# click shows its dbusmenu as a fluxbox menu (submenu, check mark, hidden and
# disabled entries) and a menu entry reaches the application; an item
# without Activate (AppIndicator) shows its menu on the left click; Passive
# items are hidden; an item that exits goes away.
cd "$(dirname "$0")/.."
if [ -z "$FBWL_PRIVATE_BUS" ]; then
    command -v dbus-run-session >/dev/null || { echo "skip dbus-run-session missing"; exit 0; }
    exec env FBWL_PRIVATE_BUS=1 dbus-run-session -- sh "$0" "$@"
fi
H=scripts/headless.sh
B=${BUILD:-build}
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
CFG=/tmp/fbwl-traytest
rm -rf $CFG; mkdir -p $CFG
printf 'session.keyFile: %s/keys\nsession.screen0.toolbar.tools: workspacename, iconbar, systemtray, clock\n' $CFG > $CFG/init
TRAY=1 FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5
check "the compositor is the StatusNotifierWatcher" \
      "$(busctl --user call org.kde.StatusNotifierWatcher /StatusNotifierWatcher org.freedesktop.DBus.Properties Get ss org.kde.StatusNotifierWatcher IsStatusNotifierHostRegistered 2>&1)" "v b true"

./$B/tests/sni-item 30 > $CFG/item1.log 2>&1 & S1=$!
sleep 1
check "the item is registered and read" "$($H remote _tray | grep -c 'id=fbwltest.*icon=(pixmap).*menu=/MenuBar.*ready=1')" 1
ICON=$($H remote _trayicons | head -1 | cut -f2)
check "it has an icon in the toolbar" "$([ -n "$ICON" ] && echo yes || echo no)" yes
X=${ICON%%,*}; R=${ICON#*,}; Y=${R%%,*}; S=${ICON##*,}; W=${S%x*}
CX=$((X + W / 2)); CY=$((Y + W / 2))

I move $CX $CY \; click 1; sleep 0.5
check "left click: Activate with the pointer position" "$(grep -c "^Activate $CX $CY" $CFG/item1.log)" 1
I move $CX $CY \; click 2; sleep 0.5
check "middle click: SecondaryActivate" "$(grep -c '^SecondaryActivate' $CFG/item1.log)" 1
I move $CX $CY \; scroll 1; sleep 0.5
check "the wheel: Scroll (down = -120, like KDE)" "$(grep -c '^Scroll -120 vertical' $CFG/item1.log)" 1

I move $CX $CY \; click 3; sleep 0.8
check "right click: its menu" "$($H remote _menu)" open
# (the item has separators at the top and end and two around a hidden entry)
want='First
--
Toggle [x]
More/
  Inner
--
Disabled (disabled)'
check "the dbusmenu as a fluxbox menu (labels, separators like GTK, check mark, submenu, hidden, disabled)" \
      "$($H remote _traymenu)" "$want"
check "AboutToShow before" "$(grep -c '^AboutToShow 0' $CFG/item1.log)" 1
I key m \; key Right \; key Return; sleep 0.5      # More > Inner
check "a menu entry reaches the application" "$(grep -c '^Event 5 clicked' $CFG/item1.log)" 1
check "and closes the menu" "$($H remote _menu)" closed

# an AppIndicator: no Activate, the left click shows the menu
./$B/tests/sni-item 30 --no-activate > $CFG/item2.log 2>&1 & S2=$!
sleep 1
check "two items" "$($H remote _trayicons | wc -l | tr -d ' ')" 2
ICON2=$($H remote _trayicons | sed -n 2p | cut -f2)
X2=${ICON2%%,*}; R2=${ICON2#*,}; Y2=${R2%%,*}
I move $((X2 + W / 2)) $((Y2 + W / 2)) \; click 1; sleep 0.8
check "no Activate: the left click shows its menu" "$($H remote _menu)" open
I key Escape; sleep 0.3

# Activate failing because the application was too slow to answer (a
# timeout, like Flameshot without a screenshot portal): it got the click,
# no menu; another error (it has no Activate of its own): its menu
kill $S2 2>/dev/null; sleep 0.5
./$B/tests/sni-item 30 --activate-error org.freedesktop.DBus.Error.NoReply > $CFG/item2.log 2>&1 & S2=$!
sleep 1
I move $((X2 + W / 2)) $((Y2 + W / 2)) \; click 1; sleep 0.8
check "Activate timed out: it got the click" "$(grep -c '^Activate' $CFG/item2.log)" 1
check "and no menu" "$($H remote _menu)" closed
kill $S2 2>/dev/null; sleep 0.5
./$B/tests/sni-item 30 --activate-error org.freedesktop.DBus.Error.UnknownMethod > $CFG/item2.log 2>&1 & S2=$!
sleep 1
I move $((X2 + W / 2)) $((Y2 + W / 2)) \; click 1; sleep 0.8
check "Activate unknown: its menu" "$($H remote _menu)" open
I key Escape; sleep 0.3

# Passive items are not shown
./$B/tests/sni-item 30 --status Passive > $CFG/item3.log 2>&1 & S3=$!
sleep 1
check "a Passive item is known" "$($H remote _tray | grep -c 'status=Passive')" 1
check "but not shown" "$($H remote _trayicons | wc -l | tr -d ' ')" 2

# an item that exits goes away
kill $S1; sleep 0.8
check "an item that exits goes away" "$($H remote _tray | grep -c "$(head -1 $CFG/item1.log | sed 's/registered //')")" 0
check "and its icon" "$($H remote _trayicons | wc -l | tr -d ' ')" 1
kill $S2 $S3 2>/dev/null

# systray.pinLeft / pinRight: those first / last, by Id, in the order given
./$B/tests/sni-item 30 --id alpha > $CFG/item4.log 2>&1 & S4=$!
sleep 0.6
./$B/tests/sni-item 30 --id beta > $CFG/item5.log 2>&1 & S5=$!
sleep 0.6
./$B/tests/sni-item 30 --id gamma > $CFG/item6.log 2>&1 & S6=$!
sleep 1
order() { $H remote _trayicons | cut -f3 | tr '\n' ' '; }
check "the order they came in" "$(order)" "alpha beta gamma "
$H remote "SetResourceValue session.screen0.systray.pinLeft gamma" >/dev/null
$H remote "SetResourceValue session.screen0.systray.pinRight Alpha" >/dev/null; sleep 0.6
check "pinLeft gamma, pinRight Alpha (any case)" "$(order)" "gamma beta alpha "
$H remote "SetResourceValue session.screen0.systray.pinLeft beta, gamma" >/dev/null; sleep 0.6
check "pinLeft beta, gamma: in that order" "$(order)" "beta gamma alpha "
# a pinned program that is not running (blueman not installed): nothing
# changes for it, the others are pinned as given; once it comes it is first
$H remote "SetResourceValue session.screen0.systray.pinLeft delta, gamma" >/dev/null
$H remote "SetResourceValue session.screen0.systray.pinRight" >/dev/null; sleep 0.6
check "pinLeft delta (not running), gamma: gamma first, no gap" "$(order)" "gamma alpha beta "
./$B/tests/sni-item 30 --id delta > $CFG/item7.log 2>&1 & S7=$!
sleep 1
check "delta starts: it is first" "$(order)" "delta gamma alpha beta "
kill $S7 2>/dev/null
kill $S4 $S5 $S6 2>/dev/null; sleep 0.5
P=$(pgrep -f "/fluxbox-wayland -d" | head -1)
$H remote Exit >/dev/null; sleep 1
check "a clean exit with tray items" "$(grep -cE 'Assertion|Aborted|Segmentation|ERROR: AddressSanitizer|runtime error' /tmp/fbwl-headless.log)" 0
$H stop
exit $fail
