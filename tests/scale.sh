#!/bin/sh
# scale.sh - session.screen0.scale (init-wayland, Configuration > Scale).
# Wayland clients and our decorations are scaled by the output scale; X11
# applications are not stretched (like KDE and Hyprland): XWayland sees the
# real resolution, X11 windows get their size in real pixels, the pointer is
# converted, and Xft.dpi is 96 x scale. Needs a working XWayland.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
LOG=$FBWL_RUN/fbwl-headless.log
# pointer positions in layout coordinates (the outputs are scaled)
I() { . $FBWL_RUN/fbwl-headless.env; FBWL_INPUT_EXTENT=$($H remote _outputs | awk '{print $2}' | cut -d, -f3) \
      WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
scale() { $H remote _outputs | grep -o 'scale=[0-9.]*'; }
# a setting in init-wayland (scale, output.HEADLESS-1.scale)
saved() { sed -n "s/^session.screen0.$1:[[:space:]]*//p" $CFG/init-wayland; }
menu() { $H remote _menu; }
animate_windows() { $H remote _windows | grep -c 'app=animate'; }
# the X11 window's size in X11 pixels, the pointer there (both as the X
# server has them: they get there after the compositor sent them)
xg() { xwininfo -name animate | awk '/Width:/ {w=$2} /Height:/ {h=$2} END {print w "x" h}'; }
xpointer() { ./$B/tests/x11-pointer | awk '{print $4}'; }
xdpi() { xrdb -query 2>/dev/null | sed -n 's/^Xft.dpi:[[:space:]]*//p'; }
CFG=$FBWL_RUN/fbwl-scaletest
rm -rf $CFG; mkdir -p $CFG
printf 'session.menuFile: %s/menu\n' $CFG > $CFG/init
printf '! test\nsession.screen0.scale:\t2\n' > $CFG/init-wayland
printf '[begin] (Test)\n  [config] (Configuration)\n[end]\n' > $CFG/menu
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
. $FBWL_RUN/fbwl-headless.env
DISPLAY=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' $LOG | head -1)
export WAYLAND_DISPLAY DISPLAY
check "the output has scale 2" "$($H remote _outputs | grep -o 'scale=[0-9.]*')" scale=2
if ! timeout 10 xwininfo -root >/dev/null 2>&1; then
    echo "skip XWayland not usable here"; $H stop; exit $fail
fi
./$B/tests/x11-animate 20 & AP=$!
wait_for 1 animate_windows >/dev/null
check "X11 sees the real resolution (1280x720), not the scaled 640x360" \
      "$(./$B/tests/x11-pointer | awk '{print $2}')" 1280x720
# the size is ours at once (X11 windows do not choose)
$H remote "MacroCmd {MoveTo 100 50} {ResizeTo 300 200}" >/dev/null
L=$($H remote _windows | grep 'app=animate')
C=$(echo "$L" | tr '\t' '\n' | sed -n 's/^client=//p'); G=$(echo "$L" | tr '\t' '\n' | sed -n 's/^geom=//p')
CW=${C%x*}; CH=${C#*x}
check "the X11 window is twice the layout size in X11 pixels" "$(wait_for "$((CW * 2))x$((CH * 2))" xg)" "$((CW * 2))x$((CH * 2))"
GX=${G%%,*}; R=${G#*,}; GY=${R%%,*}; FW=$(echo "$G" | sed 's/.*,\([0-9]*\)x.*/\1/')
# the middle of the window, in layout coordinates, is the middle in X11 pixels too
MX=$((GX + FW / 2)); MY=$((GY + 100))
I move $MX $MY
check "the pointer is converted to X11 pixels" "$(wait_for "$((MX * 2)),$((MY * 2))" xpointer)" "$((MX * 2)),$((MY * 2))"
check "Xft.dpi is 96 x 2" "$(wait_for 192 xdpi)" 192

# Configuration > Scale > 150% (after Automatic, 100%, 125%): live, saved to
# init-wayland when the Return key is done (fbwl-input waits for the
# compositor)
$H remote RootMenu >/dev/null; wait_for open menu >/dev/null
I key c; I key Right; I key d; I key Right; I key s; I key Right; I key Down; I key Down; I key Down; I key Return
check "the output has scale 1.5 now" "$(scale)" scale=1.5
check "saved in init-wayland" "$(saved scale)" 1.5
check "the rest of init-wayland is kept" "$(head -1 $CFG/init-wayland)" "! test"
I key Escape; wait_for closed menu >/dev/null
L=$($H remote _windows | grep 'app=animate'); C=$(echo "$L" | tr '\t' '\n' | sed -n 's/^client=//p')
CW=${C%x*}; CH=${C#*x}
XW=$(awk -v w=$CW -v h=$CH 'BEGIN {printf "%dx%d", int(w * 1.5 + 0.5), int(h * 1.5 + 0.5)}')
check "the X11 window is 1.5 x the layout size now" "$(wait_for "$XW" xg)" "$XW"
# Configuration > Scale > Automatic: saved as auto, each monitor its own
# from its size (a headless output has none: 1)
$H remote RootMenu >/dev/null; wait_for open menu >/dev/null
I key c; I key Right; I key d; I key Right; I key s; I key Right; I key Return
check "Automatic: saved as auto" "$(saved scale)" auto
check "Automatic: the headless output's own scale, 1" "$(scale)" scale=1
I key Escape; wait_for closed menu >/dev/null
# a monitor's own scale: the menu ticks and writes that one
printf 'session.screen0.output.HEADLESS-1.scale: 1.5\n' >> $CFG/init-wayland
reconfigure
check "the monitor's own scale 1.5" "$(scale)" scale=1.5
$H remote RootMenu >/dev/null; wait_for open menu >/dev/null
I key c; I key Right; I key d; I key Right; I key s; I key Right; I key Down; I key Down; I key Down; I key Down; I key Down; I key Return
check "Scale > 200%: into the monitor's own setting" "$(saved output.HEADLESS-1.scale)" 2
check "the global one left (auto)" "$(saved scale)" auto
check "applied: 2" "$(scale)" scale=2
I key Escape; wait_for closed menu >/dev/null
sed -i '/^session.screen0.output.HEADLESS-1.scale:/d' $CFG/init-wayland
# the line removed (no setting) and Reconfigure: automatic too
sed -i 's/^session.screen0.scale:.*/session.screen0.scale: 2/' $CFG/init-wayland
reconfigure
check "a setting again: 2" "$(scale)" scale=2
sed -i '/^session.screen0.scale:/d' $CFG/init-wayland
reconfigure
check "no setting: automatic (1)" "$(scale)" scale=1
kill $AP 2>/dev/null
$H stop
exit $fail
