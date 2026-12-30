#!/bin/sh
# margin.sh - the invisible resize area around windows (resizeMargin).
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
geom() { $H remote _windows | awk -F'\t' '$1==0 {print $10}' | sed 's/geom=//'; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
# how many of the window's tabs have not drawn every size they were
# sent: 0, the frame has the size it drew (a resize sends them when the
# button is released, so fbwl-input's drag has sent them when it returns)
configuring() { $H remote _windows | awk -F'\t' '$1==0 { for (i=1;i<=NF;i++) if (index($i,"configuring=")==1) print substr($i,13) }'; }
drawn() { wait_for 0 configuring >/dev/null; }
# gap: longer than session.doubleClickInterval (250 ms), so a drag's press
# is not taken for a double click with the one before
gap() { sleep 0.3; }
reset() { $H remote "MacroCmd {MoveTo 300 150} {ResizeTo 500 400}" >/dev/null; drawn
          G=$(geom); X=${G%%,*}; R=${G#*,}; Y=${R%%,*}; S=${G##*,}; W=${S%x*}; HH=${S#*x}; gap; }
windows() { $H remote _windows | grep -c .; }
size() { g=$(geom); echo "${g##*,}"; }
pos() { g=$(geom); echo "${g%,*}"; }

$H start >/dev/null
$H run "foot -T m"; wait_for 1 windows >/dev/null; drawn

reset
I drag $((X - 6)) $((Y + HH / 2)) $((X - 66)) $((Y + HH / 2)); drawn
check "6 px left of the frame: resizes from the left" \
      "$([ "$(size | cut -dx -f1)" -gt "$W" ] && [ "$(pos | cut -d, -f1)" -lt "$X" ] && echo yes || echo "no: $G -> $(geom)")" yes

reset
I drag $((X + W / 2)) $((Y + HH + 6)) $((X + W / 2)) $((Y + HH + 66)); drawn
check "6 px below the frame: only taller" \
      "$([ "$(size | cut -dx -f2)" -gt "$HH" ] && [ "$(size | cut -dx -f1)" = "$W" ] && echo yes || echo "no: $G -> $(geom)")" yes

reset
I drag $((X + W + 5)) $((Y + HH + 5)) $((X + W + 65)) $((Y + HH + 55)); drawn
check "outside the bottom right corner: wider and taller" \
      "$([ "$(size | cut -dx -f1)" -gt "$W" ] && [ "$(size | cut -dx -f2)" -gt "$HH" ] && echo yes || echo "no: $G -> $(geom)")" yes

reset
I move $((X + W + 30)) $((Y + HH / 2)) click 3
check "30 px away is still the desktop (root menu)" "$($H remote _menu)" open
I key Escape; wait_for closed $H remote _menu >/dev/null

# resizeMargin 0 in init-wayland switches it off
printf 'session.screen0.resizeMargin: 0\n' > $FBWL_RUN/fbwl-test-config/init-wayland
reconfigure
reset
I drag $((X - 6)) $((Y + HH / 2)) $((X - 66)) $((Y + HH / 2)); drawn
check "resizeMargin 0: next to the frame is desktop" "$(size)" "${W}x${HH}"

$H stop
exit $fail
