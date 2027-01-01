#!/bin/sh
# roundcorners.sh - fluxbox' round corners (#11): window.roundCorners cut
# out of the frame where it has a titlebar (top) or a handle (bottom; a
# shaded window's too), as fluxbox does: a maximized window keeps them, a
# fullscreen one (no decorations) is square; menu.roundCorners; the
# style's toolbar.shaped (the corners off the screen's edge) and slit.shaped
# (fluxbox-wayland); the radius from the style (window.roundCorners.radius,
# 0: square). The desktop shows where they are cut, and a click there goes
# to what is under them.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
wfield() { $H remote _windows | awk -F'\t' -v t="title=$1" -v f="$2" '{ok=0; v=""; for (i=1;i<=NF;i++) { if ($i==t) ok=1; if (index($i,f"=")==1) v=substr($i,length(f)+2) } if (ok) print v}'; }
shot() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY grim -t ppm $FBWL_RUN/fbwl-rc${1:-}.ppm; }
# the colour of pixel x,y in the last shot (SHOT=-under: the one taken
# without what is checked): r,g,b
px() {
    python3 - $FBWL_RUN/fbwl-rc${SHOT:-}.ppm "$1" "$2" <<'PY'
import sys
data = open(sys.argv[1], 'rb').read(); parts = data.split(maxsplit=4)
W = int(parts[1]); px = parts[4]; x, y = int(sys.argv[2]), int(sys.argv[3])
i = (y * W + x) * 3
print("%d,%d,%d" % (px[i], px[i + 1], px[i + 2]))
PY
}
# the four corner pixels of a box x,y,WxH: "desk" where the desktop shows
corners() {
    echo "$1" | awk -F'[,x]' '{print $1, $2, $1 + $3 - 1, $2 + $4 - 1}' | {
        read x0 y0 x1 y1
        out=
        for p in "$x0 $y0" "$x1 $y0" "$x0 $y1" "$x1 $y1"; do
            [ "$(px $p)" = "$DESK" ] && out="$out desk" || out="$out frame"
        done
        echo $out
    }
}
# a pixel well inside each corner's curve: the frame
inside() {
    echo "$1" | awk -F'[,x]' '{print $1 + 5, $2 + 5, $1 + $3 - 6, $2 + $4 - 6}' | {
        read x0 y0 x1 y1
        n=0
        for p in "$x0 $y0" "$x1 $y0" "$x0 $y1" "$x1 $y1"; do
            [ "$(px $p)" = "$DESK" ] || n=$((n + 1))
        done
        echo $n
    }
}

CFG=$FBWL_RUN/fbwl-roundcornerstest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n  [exec] (One) {true}\n  [exec] (Two) {true}\n  [config] (Configuration)\n[end]\n' > $CFG/menu
: > $CFG/keys
printf 'window.roundCorners: TopLeft TopRight BottomLeft BottomRight\nmenu.roundCorners: TopLeft TopRight BottomLeft BottomRight\ntoolbar.shaped: true\n' > $CFG/overlay
# the apps file's [RoundCorners]: square for one program, other corners
# and radius for another
printf '[app] (title=square)\n  [RoundCorners] {none}\n[end]\n[app] (title=topleft)\n  [RoundCorners] {TopLeft 12}\n[end]\n' > $CFG/apps
cat > $CFG/init <<EOT
session.menuFile: $CFG/menu
session.keyFile: $CFG/keys
session.appsFile: $CFG/apps
session.styleOverlay: $CFG/overlay
session.screen0.toolbar.widthPercent: 60
EOT
# no resize area around the windows: a click beside one is on the desktop
printf 'session.screen0.resizeMargin: 0\n' > $CFG/init-wayland
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
. $FBWL_RUN/fbwl-headless.env

WAYLAND_DISPLAY=$WAYLAND_DISPLAY CSD_TITLE=A ./$B/tests/csd-client 120 0 & CA=$!
wait_for A focused_title >/dev/null; $H remote "MoveTo 100 100" >/dev/null
WAYLAND_DISPLAY=$WAYLAND_DISPLAY CSD_TITLE=B ./$B/tests/csd-client 120 0 & CB=$!
wait_for B focused_title >/dev/null; $H remote "MacroCmd {MoveTo 700 100} {Shade}" >/dev/null
drawn; sleep 0.3
shot
DESK=$(px 640 650)
GA=$(wfield A geom); GB=$(wfield B geom)
check "window.roundCorners: the desktop shows in all four corners" "$(corners "$GA")" "desk desk desk desk"
check "and the frame inside their curves" "$(inside "$GA")" 4
check "shaded: its titlebar's four corners round" "$(corners "$GB")" "desk desk desk desk"

# a click in a cut out corner goes to the desktop: A keeps no focus
I move $(echo "$GA" | awk -F, '{print $1, $2}') click 1
check "a click in a cut out corner: not on the window" "$(focused_title)" B
I move $(echo "$GA" | awk -F, '{print $1 + 6, $2 + 6}') click 1
check "inside the curve: on it" "$(wait_for A focused_title)" A

# maximized: still round (fluxbox); fullscreen: no decorations, square
$H remote Maximize >/dev/null; drawn; sleep 0.3; shot
check "maximized: still round, as in fluxbox" "$(corners "$(wfield A geom)" | cut -d' ' -f1-2)" "desk desk"
$H remote "MacroCmd {Maximize} {Fullscreen}" >/dev/null; drawn; sleep 0.3; shot
check "fullscreen: square" "$(corners "$(wfield A geom)")" "frame frame frame frame"
$H remote Fullscreen >/dev/null; drawn

# the menu: where its corners are cut, what is under it shows (compared
# with a shot without it, it may be over a window)
I move 500 450; sleep 0.3; shot -under
$H remote RootMenu >/dev/null; wait_for open $H remote _menu >/dev/null; sleep 0.3; shot
MG=$($H remote _menus | head -1 | cut -d' ' -f1,2 | tr ' ' ',')
under() {
    echo "$1" | awk -F'[,x]' '{print $1, $2, $1 + $3 - 1, $2 + $4 - 1}' | {
        read x0 y0 x1 y1
        out=
        for p in "$x0 $y0" "$x1 $y0" "$x0 $y1" "$x1 $y1"; do
            [ "$(px $p)" = "$(SHOT=-under px $p)" ] && out="$out under" || out="$out menu"
        done
        echo $out
    }
}
check "menu.roundCorners: what is under it shows in its four corners" "$(under "$MG")" "under under under under"
$H remote HideMenus >/dev/null
# the toolbar (BottomCenter: its top corners)
TG=$($H remote _toolbar | tr '\t' '\n' | sed -n 's/^geom=//p')
check "toolbar.shaped at BottomCenter: its top corners, not the ones at the screen's edge" "$(corners "$TG")" "desk desk frame frame"

# the radius: 16 cuts deeper than 8 (3,3 in from the corner goes too), 0 none
$H remote "MacroCmd {Maximize} {MoveTo 100 100}" >/dev/null
printf 'window.roundCorners: TopLeft TopRight BottomLeft BottomRight\nwindow.roundCorners.radius: 16\n' > $CFG/overlay
reconfigure; drawn; sleep 0.3; shot
GA=$(wfield A geom)
deeper() { echo "$GA" | awk -F, '{print $1 + 3, $2 + 3}' | { read x y; [ "$(px $x $y)" = "$DESK" ] && echo desk || echo frame; }; }
check "window.roundCorners.radius 16: cut deeper" "$(deeper)" desk
printf 'window.roundCorners: TopLeft TopRight BottomLeft BottomRight\nwindow.roundCorners.radius: 0\n' > $CFG/overlay
reconfigure; drawn; sleep 0.3; shot
check "radius 0: square" "$(corners "$(wfield A geom)")" "frame frame frame frame"

# without roundCorners in the style: square
: > $CFG/overlay
reconfigure; drawn; sleep 0.3; shot
check "a style without them: square" "$(corners "$(wfield A geom)")" "frame frame frame frame"

# Configuration > Round Corners writes the overlay, the rest of it kept,
# and the style is read again: Windows > Top Left on
printf '! mine\nwindow.justify: left\n' > $CFG/overlay
reconfigure
item() { $H remote "_menuitem $1"; }
has_item() { [ "$(item "$1")" != none ]; }
to_item() { wait_until has_item "$1"; I move $(item "$1"); }
I move 500 450
$H remote RootMenu >/dev/null; wait_for open $H remote _menu >/dev/null
to_item Configuration; to_item "Round Corners"; to_item Windows; to_item "Top Left"
reloaded I click 1
check "Round Corners > Windows > Top Left: written to the overlay, its lines kept" \
      "$(tr '\t' ' ' < $CFG/overlay | tr '\n' '|')" "! mine|window.justify: left|window.roundCorners: TopLeft|"
check "and the menu stays open" "$($H remote _menu)" open
$H remote HideMenus >/dev/null; drawn; sleep 0.3; shot
check "the window's top left corner round now, the others not" "$(corners "$(wfield A geom)")" "desk frame frame frame"
# big corners leave room (radius 30): the first titlebar button and the
# toolbar's first tool start inside the curve, the menu is wider for its
# title and rows; a window's bottom corners stay in its handle (the client
# above it is not cut: no step there)
firstbutton() { $H remote "_buttons $(($($H remote _windows | grep -n 'title=A' | cut -d: -f1) - 1))" | head -1 | cut -f2 | cut -d, -f1; }
firsttool() { $H remote _toolbar | tr '\t' '\n' | sed -n 's/^tools=//p' | cut -d' ' -f1 | sed 's/.*@//; s/+.*//'; }
menuw() {
    I move 500 450
    $H remote RootMenu >/dev/null; wait_for open $H remote _menu >/dev/null
    $H remote _menus | head -1 | cut -d' ' -f2 | cut -dx -f1
    $H remote HideMenus >/dev/null
}
big() { printf 'window.roundCorners: TopLeft TopRight BottomLeft BottomRight\nmenu.roundCorners: TopLeft TopRight BottomLeft BottomRight\ntoolbar.shaped: true\nwindow.roundCorners.radius: %s\nmenu.roundCorners.radius: %s\ntoolbar.roundCorners.radius: %s\n' $1 $1 $1 > $CFG/overlay; }
big 8; reconfigure; drawn
B8=$(firstbutton); T8=$(firsttool); M8=$(menuw)
big 30; reconfigure; drawn; sleep 0.3
check "radius 30: the first titlebar button moved in" "$([ "$(firstbutton)" -gt "$B8" ] && echo yes)" yes
check "the toolbar's first tool moved in" "$([ "$(firsttool)" -gt "$T8" ] && echo yes)" yes
check "the menu wider, for its content to be inside the curves" "$([ "$(menuw)" -gt "$M8" ] && echo yes)" yes
shot
atop() { echo "$(wfield A geom)" | awk -F'[,x]' '{print $1 + 3, $2 + $4 - 6}' | { read x y; [ "$(px $x $y)" = "$DESK" ] && echo cut || echo frame; }; }
# the program's picture is cut with the frame (the bundled wlroots' rounded
# clip): the curve goes on past the handle, no step there
check "radius 30: the bottom corners as round (the handle's top row cut at the curve)" "$(atop)" cut
: > $CFG/overlay
reconfigure

# the border follows the curve (a red one, 2 wide): halfway along the
# top left curve, inside the band between the radius and the radius less
# the border, the border's colour (the titlebar's was there)
printf 'window.roundCorners: TopLeft TopRight BottomLeft BottomRight\nwindow.roundCorners.radius: 12\nwindow.borderWidth: 2\nwindow.focus.borderColor: #ff0000\nwindow.unfocus.borderColor: #ff0000\nwindow.borderColor: #ff0000\n' > $CFG/overlay
reconfigure; drawn; sleep 0.3; shot
reddish() { echo "$1" | awk -F, '{print ($1 > 200 && $2 < 60 && $3 < 60) ? "border" : "not " $0}'; }
onCurve() { echo "$(wfield A geom)" | awk -F, '{print $1 + 4, $2 + 4}' | { read x y; reddish "$(px $x $y)"; }; }
check "the border along the round corner" "$(onCurve)" border
# radius 30 with a 2 wide red border: the bottom left curve goes on past the
# handle beside the client. Its picture is cut there (the desktop shows
# where a square corner had the client), the border follows the curve (red
# on it), and a click there goes to the desktop
printf 'window.roundCorners: TopLeft TopRight BottomLeft BottomRight\nwindow.roundCorners.radius: 30\nwindow.borderWidth: 2\nwindow.focus.borderColor: #ff0000\nwindow.unfocus.borderColor: #ff0000\nwindow.borderColor: #ff0000\n' > $CFG/overlay
reconfigure; drawn; sleep 0.3; shot
GA=$(wfield A geom)
# above the handle, 2 in from the left (the client's first column), 14 up:
# 32 from the curve's centre (30, fh - 30), outside it
clientCut() { echo "$GA" | awk -F'[,x]' '{print $1 + 2, $2 + $4 - 14}' | { read x y; [ "$(px $x $y)" = "$DESK" ] && echo cut || echo "not $(px $x $y)"; }; }
check "radius 30: the client's bottom left corner cut with the frame" "$(clientCut)" cut
# the band there: 45 degrees along the curve from its centre, 29 out (the
# band is 28 to 30)
bandRed() { echo "$GA" | awk -F'[,x]' '{r = 29; print int($1 + 30 - r * 0.7071), int($2 + $4 - 30 + r * 0.7071)}' | { read x y; reddish "$(px $x $y)"; }; }
check "and the border along the curve beside the client" "$(bandRed)" border
focus_before=$(focused_title)
I move $(echo "$GA" | awk -F'[,x]' '{print $1 + 2, $2 + $4 - 14}') click 1
check "a click in the client's cut corner is not on the window" "$(focused_title)" "$focus_before"
: > $CFG/overlay
reconfigure; drawn

# a number item is measured at its widest: the menu is as wide with the
# radius at 8 as at 50 (it was narrower, and "Window Radius: 10" cut off)
rcwidth() {
    I move 500 450
    $H remote RootMenu >/dev/null; wait_for open $H remote _menu >/dev/null
    to_item Configuration; to_item "Round Corners"
    wait_until test -n "$($H remote _menus | sed -n 3p)"
    $H remote _menus | sed -n 3p | cut -d' ' -f2 | cut -dx -f1
    $H remote HideMenus >/dev/null
}
printf 'window.roundCorners.radius: 8\n' > $CFG/overlay; reconfigure; W8=$(rcwidth)
printf 'window.roundCorners.radius: 50\n' > $CFG/overlay; reconfigure; W50=$(rcwidth)
check "the Round Corners menu as wide at radius 8 as at 50" "$W8" "$W50"
: > $CFG/overlay
reconfigure

# toolbar.roundCorners: all four round; with radius 24 the toolbar as high
# as two of them need (48), with 8 its own height
tbgeom() { $H remote _toolbar | tr '\t' '\n' | sed -n 's/^geom=//p'; }
H0=$(tbgeom | cut -dx -f2)
printf 'toolbar.roundCorners: TopLeft TopRight BottomLeft BottomRight\ntoolbar.roundCorners.radius: 8\n' > $CFG/overlay
reconfigure; drawn; sleep 0.3; shot
check "toolbar.roundCorners, radius 8: its four corners round" "$(corners "$(tbgeom)")" "desk desk desk desk"
check "and its height as it was" "$(tbgeom | cut -dx -f2)" "$H0"
printf 'toolbar.roundCorners: TopLeft TopRight BottomLeft BottomRight\ntoolbar.roundCorners.radius: 24\n' > $CFG/overlay
reconfigure; drawn; sleep 0.3; shot
check "radius 24: as high as two corners need" "$(tbgeom | cut -dx -f2)" 48
check "its four corners round" "$(corners "$(tbgeom)")" "desk desk desk desk"
printf 'toolbar.roundCorners: TopLeft\ntoolbar.roundCorners.radius: 24\n' > $CFG/overlay
reconfigure; drawn
check "one corner of 24: as high as it (24, or its own if higher)" "$(tbgeom | cut -dx -f2)" "$([ "$H0" -gt 24 ] && echo "$H0" || echo 24)"
: > $CFG/overlay
reconfigure

# [RoundCorners] {none}: square; {TopLeft 12}: only that one, radius 12;
# the other windows as the style says (what is under a corner compared
# with a shot taken before the windows came: A may be behind them)
printf 'window.roundCorners: TopLeft TopRight BottomLeft BottomRight\nwindow.roundCorners.radius: 8\n' > $CFG/overlay
reconfigure; drawn; sleep 0.3; shot -under
WAYLAND_DISPLAY=$WAYLAND_DISPLAY CSD_TITLE=square ./$B/tests/csd-client 60 0 & CS=$!
wait_for square focused_title >/dev/null; $H remote "MoveTo 500 100" >/dev/null
WAYLAND_DISPLAY=$WAYLAND_DISPLAY CSD_TITLE=topleft ./$B/tests/csd-client 60 0 & CT=$!
wait_for topleft focused_title >/dev/null; $H remote "MoveTo 500 400" >/dev/null
drawn; sleep 0.3; shot
# a window's corners: "under" where what was under it shows
undercorners() {
    echo "$1" | awk -F'[,x]' '{print $1, $2, $1 + $3 - 1, $2 + $4 - 1}' | {
        read x0 y0 x1 y1
        out=
        for p in "$x0 $y0" "$x1 $y0" "$x0 $y1" "$x1 $y1"; do
            [ "$(px $p)" = "$(SHOT=-under px $p)" ] && out="$out under" || out="$out frame"
        done
        echo $out
    }
}
check "apps [RoundCorners] {none}: square" "$(wfield square corners) $(undercorners "$(wfield square geom)")" "none frame frame frame frame"
check "{TopLeft 12}: only its top left corner round" "$(wfield topleft corners) $(undercorners "$(wfield topleft geom)")" "TopLeft 12 under frame frame frame"
check "a window without a rule: the style's" "$(wfield A corners)" "TopLeft TopRight BottomLeft BottomRight 8"
kill $CS $CT 2>/dev/null; wait $CS $CT 2>/dev/null
: > $CFG/overlay
reconfigure

# slit.shaped: at RightCenter its two left corners; the dock app (no
# bevel: it fills the slit to its edge, as gkrellm) cut with them
X=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' $FBWL_RUN/fbwl-headless.log | head -1)
if DISPLAY=$X timeout 10 sh -c 'xdpyinfo >/dev/null 2>&1 || xwininfo -root >/dev/null 2>&1'; then
    printf 'slit.shaped: true\nslit.bevelWidth: 0\nslit.borderWidth: 0\nslit: flat solid\nslit.color: #ff0000\n' > $CFG/overlay
    $H remote "SetResourceValue session.screen0.slit.placement RightCenter" >/dev/null
    reconfigure
    DISPLAY=$X ./$B/tests/x11-icon 60 fbwl-rcdock dock 64x64 > $CFG/dock.out 2>&1 & DK=$!
    slitgeom() { $H remote _slit | head -1 | tr '\t' '\n' | sed -n 's/^geom=//p'; }
    wait_until test -n "$(slitgeom)"; sleep 0.5; shot
    check "slit.shaped at RightCenter: its left corners, the dock app cut with them, not the ones at the screen's edge" "$(corners "$(slitgeom)")" "desk frame desk frame"
    # slit.roundCorners: the ones it says, over shaped's (the right ones too,
    # at the screen's edge)
    printf 'slit.shaped: true\nslit.roundCorners: TopLeft TopRight\nslit.bevelWidth: 0\nslit.borderWidth: 0\nslit: flat solid\nslit.color: #ff0000\n' > $CFG/overlay
    reconfigure; sleep 0.5; shot
    check "slit.roundCorners TopLeft TopRight: those, over shaped's" "$(corners "$(slitgeom)")" "desk desk frame frame"
    kill $DK 2>/dev/null; wait $DK 2>/dev/null
else
    echo "skip slit.shaped: XWayland not usable here"
fi

kill $CA $CB 2>/dev/null; wait $CA $CB 2>/dev/null
stopped
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer' $FBWL_RUN/fbwl-headless.log)" 0
exit $fail
