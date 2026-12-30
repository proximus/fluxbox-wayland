#!/bin/sh
# icons.sh - window icons in the iconbar, in the tabs, in the MenuIcon
# titlebar button and in the client menu: from X11 clients (_NET_WM_ICON,
# also when it changes), from Wayland clients (xdg-toplevel-icon: images or
# an icon name), else from the icon theme by the app's desktop entry;
# iconbar.usePixmap and tabs.usePixmap switch them off; a MenuIcon button
# shows the menu symbol.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
win() { $H remote _windows | grep "app=$1"; }
field() { tr '\t' '\n' | sed -n "s/^$1=//p"; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
# the icon of the window of that app, how many windows it has
icon() { win "$1" | field icon; }
windows() { win "$1" | grep -c .; }
menu() { $H remote _menu; }
tabbed() { $H remote _windows | grep -c -E "tabs=[2-9]"; }
# pixels of a colour (red, yellow, blue, magenta) in the screenshot:
# "<inside the frame of window $2> <outside it> [<inside the rect $4>]"
count() {
    . $FBWL_RUN/fbwl-headless.env
    WAYLAND_DISPLAY=$WAYLAND_DISPLAY grim -t ppm $FBWL_RUN/fbwl-icons.ppm
    python3 - $FBWL_RUN/fbwl-icons.ppm "$1" "$2" "$3" <<'PY'
import re, sys
f, colour, geom, rect = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
data = open(f, 'rb').read(); parts = data.split(maxsplit=4)
W, H = int(parts[1]), int(parts[2]); px = parts[4]
# each channel within 15 of the colour; the lookahead finds overlapping
# matches, only those at a pixel boundary count
hi, lo = b'[\xf0-\xff]', b'[\x00-\x0f]'
pat = {'red': hi + lo + lo, 'yellow': hi + hi + lo, 'blue': lo + lo + hi, 'magenta': hi + lo + hi}[colour]
def box(g):
    xy, wh = g.rsplit(',', 1); x, y = map(int, xy.split(',')); w, h = map(int, wh.split('x'))
    return x, y, w, h
fx, fy, fw, fh = box(geom)
r = box(rect) if rect else None
inside = outside = inrect = 0
for m in re.finditer(b'(?=' + pat + b')', px, re.S):
    i = m.start()
    if i % 3:
        continue
    x, y = (i // 3) % W, (i // 3) // W
    if fx <= x < fx + fw and fy <= y < fy + fh:
        inside += 1
    else:
        outside += 1
    if r and r[0] <= x < r[0] + r[2] and r[1] <= y < r[1] + r[3]:
        inrect += 1
print(inside, outside, inrect if r else '')
PY
}
some() { [ "$1" -gt 20 ] && echo yes || echo no; } # an icon, not a stray pixel

CFG=$FBWL_RUN/fbwl-iconstest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.keyFile: %s/keys\n' $CFG $CFG > $CFG/init
printf 'session.screen0.iconbar.usePixmap: true\nsession.screen0.tabs.usePixmap: true\n' >> $CFG/init
printf 'session.screen0.titlebar.left: Stick\nsession.screen0.toolbar.visible: true\n' >> $CFG/init
# the test application's desktop entry and icon (magenta) after the system's
export XDG_DATA_DIRS="${XDG_DATA_DIRS:-/usr/local/share:/usr/share}:$PWD/tests/data/share"
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
. $FBWL_RUN/fbwl-headless.env
X=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' $FBWL_RUN/fbwl-headless.log | head -1)

x11=yes
if ! DISPLAY=$X timeout 10 sh -c 'xdpyinfo >/dev/null 2>&1 || xwininfo -root >/dev/null 2>&1'; then
    echo "skip XWayland not usable here: the X11 tests"
    x11=no
fi

if [ $x11 = yes ]; then
# --- X11: _NET_WM_ICON, red 16x16 and 32x32
DISPLAY=$X ./$B/tests/x11-icon 30 fbwl-x11icon > $FBWL_RUN/fbwl-x11icon.id & XP=$!
check "X11: the icon from _NET_WM_ICON" "$(wait_for "pixmap:16x16,32x32" icon fbwl-x11icon)" "pixmap:16x16,32x32"
L=$(win fbwl-x11icon)
set -- $(count red "$(echo "$L" | field geom)")
check "X11: the icon in the tab" "$(some $1)" yes
check "X11: the icon in the iconbar" "$(some $2)" yes
# the application changes it: 4x4 yellow (xprop sets up to 64 values)
WID=$(cat $FBWL_RUN/fbwl-x11icon.id)
V=4,4; i=0; while [ $i -lt 16 ]; do V="$V,0xffffff00"; i=$((i + 1)); done
DISPLAY=$X xprop -id "$WID" -f _NET_WM_ICON 32c -set _NET_WM_ICON "$V"
check "X11: a changed _NET_WM_ICON" "$(wait_for "pixmap:4x4" icon fbwl-x11icon)" "pixmap:4x4"
L=$(win fbwl-x11icon)
set -- $(count yellow "$(echo "$L" | field geom)")
check "X11: the new icon shown" "$(some $1) $(some $2)" "yes yes"
set -- $(count red "$(echo "$L" | field geom)")
check "X11: the old icon gone" "$1 $2" "0 0"
# removed: the icon theme by class (nothing for this class)
DISPLAY=$X xprop -id "$WID" -remove _NET_WM_ICON
check "X11: no icon after it was removed" "$(wait_for none icon fbwl-x11icon)" none
kill $XP 2>/dev/null; wait $XP 2>/dev/null; wait_for 0 windows fbwl-x11icon >/dev/null
fi

# --- Wayland: xdg-toplevel-icon with an image (blue 32x32)
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 30 0 icon & CP=$!
check "Wayland: the icon image from xdg-toplevel-icon" "$(wait_for "pixmap:32x32" icon csd)" "pixmap:32x32"
L=$(win csd)
set -- $(count blue "$(echo "$L" | field geom)")
check "Wayland: the icon in the tab and the iconbar" "$(some $1) $(some $2)" "yes yes"
kill $CP 2>/dev/null; wait $CP 2>/dev/null; wait_for 0 windows csd >/dev/null

# --- Wayland: xdg-toplevel-icon with an icon name (from the theme)
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 30 0 iconname fbwl-test-icon & CP=$!
check "Wayland: the icon name from xdg-toplevel-icon" "$(wait_for "name:fbwl-test-icon" icon csd)" "name:fbwl-test-icon"
L=$(win csd)
set -- $(count magenta "$(echo "$L" | field geom)")
check "Wayland: the named icon in the tab and the iconbar" "$(some $1) $(some $2)" "yes yes"
kill $CP 2>/dev/null; wait $CP 2>/dev/null; wait_for 0 windows csd >/dev/null

# --- no icon from the application: its desktop entry's (Icon=fbwl-test-icon)
if [ $x11 = yes ]; then
DISPLAY=$X ./$B/tests/x11-icon 60 fbwl-test-app none > /dev/null & XP=$!
wait_for 1 windows fbwl-test-app >/dev/null
L=$(win fbwl-test-app)
check "the desktop entry's icon" "$(echo "$L" | field icon | sed 's|.*/||')" fbwl-test-icon.png
set -- $(count magenta "$(echo "$L" | field geom)")
check "the desktop entry's icon in the tab and the iconbar" "$(some $1) $(some $2)" "yes yes"

# --- usePixmap off; the icon in the MenuIcon button
printf 'session.screen0.iconbar.usePixmap: false\nsession.screen0.tabs.usePixmap: false\n' > $CFG/init-wayland
printf 'session.screen0.titlebar.left: MenuIcon\n' >> $CFG/init-wayland
reconfigure
ID=$($H remote _windows | grep -n "app=fbwl-test-app" | cut -d: -f1); ID=$((ID - 1))
MB=$($H remote _buttons $ID | awk -F'\t' '$1 == "MenuIcon" {print $2}')
check "a MenuIcon button" "$([ -n "$MB" ] && echo yes)" yes
L=$(win fbwl-test-app)
set -- $(count magenta "$(echo "$L" | field geom)" "$MB")
check "usePixmap false: no icon in the iconbar" "$2" 0
check "usePixmap false: no icon in the titlebar, the menu symbol in the button" "$1 $3" "0 0"
# tabs.usePixmap true with a MenuIcon button: the icon in the tab, the button
# the menu symbol (not the icon twice)
printf 'session.screen0.iconbar.usePixmap: false\nsession.screen0.tabs.usePixmap: true\nsession.screen0.titlebar.left: MenuIcon\n' > $CFG/init-wayland
reconfigure
set -- $(count magenta "$(echo "$L" | field geom)" "$MB")
check "tabs.usePixmap and MenuIcon: the icon in the tab, the menu symbol in the button" "$(some $(($1 - $3))) $3" "yes 0"
# with a second tab the tabs show the icons and the button the menu symbol
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 20 0 iconname fbwl-test-icon >/dev/null & T2=$!
# Attach is done when the remote command returns
wait_for 1 windows csd >/dev/null; $H remote "Attach (title=.*)" >/dev/null
ID2=$($H remote _windows | grep -n -E "tabs=[2-9]" | cut -d: -f1 | head -1)
if [ -n "$ID2" ]; then
    ID2=$((ID2 - 1))
    MB2=$($H remote _buttons $ID2 | awk -F'\t' '$1 == "MenuIcon" {print $2}')
    G2=$($H remote _windows | sed -n "$((ID2 + 1))p" | tr '\t' '\n' | sed -n 's/^geom=//p')
    set -- $(count magenta "$G2" "$MB2")
    check "several tabs: the icons in the tabs, not in the button" "$(some $(($1 - $3))) $3" "yes 0"
else
    check "several tabs in one window" no yes
fi
kill $T2 2>/dev/null; wait $T2 2>/dev/null; wait_for 0 tabbed >/dev/null
printf 'session.screen0.iconbar.usePixmap: false\nsession.screen0.tabs.usePixmap: false\nsession.screen0.titlebar.left: MenuIcon\n' > $CFG/init-wayland
reconfigure
# the client menu shows it too (clientMenu.usePixmap)
$H remote ClientMenu >/dev/null; wait_for open menu >/dev/null
set -- $(count magenta "$(echo "$L" | field geom)" "$MB")
check "the icon in the client menu" "$(some $(($1 + $2)))" yes
$H remote HideMenus >/dev/null
kill $XP 2>/dev/null; wait $XP 2>/dev/null
fi

$H stop >/dev/null 2>&1
[ $fail -eq 0 ] && echo "all icon tests passed"
exit $fail
