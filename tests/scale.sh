#!/bin/sh
# scale.sh - session.screen0.scale (init-wayland, Configuration > Scale).
# Wayland clients and our decorations are scaled by the output scale; X11
# applications are not stretched (like KDE and Hyprland): XWayland sees the
# real resolution, X11 windows get their size in real pixels, the pointer is
# converted, and Xft.dpi is 96 x scale. Needs a working XWayland.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
LOG=/tmp/fbwl-headless.log
# pointer positions in layout coordinates (the outputs are scaled)
I() { . /tmp/fbwl-headless.env; FBWL_INPUT_EXTENT=$($H remote _outputs | awk '{print $2}' | cut -d, -f3) \
      WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
CFG=/tmp/fbwl-scaletest
rm -rf $CFG; mkdir -p $CFG
printf 'session.menuFile: %s/menu\n' $CFG > $CFG/init
printf '! test\nsession.screen0.scale:\t2\n' > $CFG/init-wayland
printf '[begin] (Test)\n  [config] (Configuration)\n[end]\n' > $CFG/menu
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5
. /tmp/fbwl-headless.env
DISPLAY=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' $LOG | head -1)
export WAYLAND_DISPLAY DISPLAY
check "the output has scale 2" "$($H remote _outputs | grep -o 'scale=[0-9.]*')" scale=2
if ! timeout 10 xwininfo -root >/dev/null 2>&1; then
    echo "skip XWayland not usable here"; $H stop; exit $fail
fi
./$B/tests/x11-animate 20 & AP=$!
sleep 2
check "X11 sees the real resolution (1280x720), not the scaled 640x360" \
      "$(./$B/tests/x11-pointer | awk '{print $2}')" 1280x720
$H remote "MacroCmd {MoveTo 100 50} {ResizeTo 300 200}" >/dev/null; sleep 0.8
L=$($H remote _windows | grep 'app=animate')
C=$(echo "$L" | tr '\t' '\n' | sed -n 's/^client=//p'); G=$(echo "$L" | tr '\t' '\n' | sed -n 's/^geom=//p')
CW=${C%x*}; CH=${C#*x}
XG=$(xwininfo -name animate | awk '/Width:/ {w=$2} /Height:/ {h=$2} END {print w "x" h}')
check "the X11 window is twice the layout size in X11 pixels" "$XG" "$((CW * 2))x$((CH * 2))"
GX=${G%%,*}; R=${G#*,}; GY=${R%%,*}; FW=$(echo "$G" | sed 's/.*,\([0-9]*\)x.*/\1/')
# the middle of the window, in layout coordinates, is the middle in X11 pixels too
MX=$((GX + FW / 2)); MY=$((GY + 100))
I move $MX $MY; sleep 0.3
check "the pointer is converted to X11 pixels" "$(./$B/tests/x11-pointer | awk '{print $4}')" "$((MX * 2)),$((MY * 2))"
check "Xft.dpi is 96 x 2" "$(xrdb -query 2>/dev/null | sed -n 's/^Xft.dpi:[[:space:]]*//p')" 192

# Configuration > Scale > 150% (after Automatic, 100%, 125%): live, saved to init-wayland
$H remote RootMenu >/dev/null; sleep 0.3
I key c; I key Right; I key d; I key Right; I key s; I key Right; I key Down; I key Down; I key Down; I key Return; sleep 1
check "the output has scale 1.5 now" "$($H remote _outputs | grep -o 'scale=[0-9.]*')" scale=1.5
check "saved in init-wayland" "$(sed -n 's/^session.screen0.scale:[[:space:]]*//p' $CFG/init-wayland)" 1.5
check "the rest of init-wayland is kept" "$(head -1 $CFG/init-wayland)" "! test"
I key Escape; sleep 0.5
L=$($H remote _windows | grep 'app=animate'); C=$(echo "$L" | tr '\t' '\n' | sed -n 's/^client=//p')
CW=${C%x*}; CH=${C#*x}
XG=$(xwininfo -name animate | awk '/Width:/ {w=$2} /Height:/ {h=$2} END {print w "x" h}')
check "the X11 window is 1.5 x the layout size now" "$XG" \
      "$(awk -v w=$CW -v h=$CH 'BEGIN {printf "%dx%d", int(w * 1.5 + 0.5), int(h * 1.5 + 0.5)}')"
# Configuration > Scale > Automatic: saved as auto, each monitor its own
# from its size (a headless output has none: 1)
$H remote RootMenu >/dev/null; sleep 0.3
I key c; I key Right; I key d; I key Right; I key s; I key Right; I key Return; sleep 1
check "Automatic: saved as auto" "$(sed -n 's/^session.screen0.scale:[[:space:]]*//p' $CFG/init-wayland)" auto
check "Automatic: the headless output's own scale, 1" "$($H remote _outputs | grep -o 'scale=[0-9.]*')" scale=1
I key Escape; sleep 0.3
# a monitor's own scale: the menu ticks and writes that one
printf 'session.screen0.output.HEADLESS-1.scale: 1.5\n' >> $CFG/init-wayland
$H remote Reconfigure >/dev/null; sleep 0.8
check "the monitor's own scale 1.5" "$($H remote _outputs | grep -o 'scale=[0-9.]*')" scale=1.5
$H remote RootMenu >/dev/null; sleep 0.3
I key c; I key Right; I key d; I key Right; I key s; I key Right; I key Down; I key Down; I key Down; I key Down; I key Down; I key Return; sleep 1
check "Scale > 200%: into the monitor's own setting" "$(sed -n 's/^session.screen0.output.HEADLESS-1.scale:[[:space:]]*//p' $CFG/init-wayland)" 2
check "the global one left (auto)" "$(sed -n 's/^session.screen0.scale:[[:space:]]*//p' $CFG/init-wayland)" auto
check "applied: 2" "$($H remote _outputs | grep -o 'scale=[0-9.]*')" scale=2
I key Escape; sleep 0.3
sed -i '/^session.screen0.output.HEADLESS-1.scale:/d' $CFG/init-wayland
# the line removed (no setting) and Reconfigure: automatic too
sed -i 's/^session.screen0.scale:.*/session.screen0.scale: 2/' $CFG/init-wayland
$H remote Reconfigure >/dev/null; sleep 0.8
check "a setting again: 2" "$($H remote _outputs | grep -o 'scale=[0-9.]*')" scale=2
sed -i '/^session.screen0.scale:/d' $CFG/init-wayland
$H remote Reconfigure >/dev/null; sleep 0.8
check "no setting: automatic (1)" "$($H remote _outputs | grep -o 'scale=[0-9.]*')" scale=1
kill $AP 2>/dev/null
$H stop
exit $fail
