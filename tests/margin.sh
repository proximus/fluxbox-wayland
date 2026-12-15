#!/bin/sh
# margin.sh - the invisible resize area around windows (resizeMargin).
cd "$(dirname "$0")/.."
H=scripts/headless.sh
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
geom() { $H remote _windows | awk -F'\t' '$1==0 {print $10}' | sed 's/geom=//'; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
reset() { $H remote "MacroCmd {MoveTo 300 150} {ResizeTo 500 400}" >/dev/null; sleep 0.5
          G=$(geom); X=${G%%,*}; R=${G#*,}; Y=${R%%,*}; S=${G##*,}; W=${S%x*}; HH=${S#*x}; }
size() { g=$(geom); echo "${g##*,}"; }
pos() { g=$(geom); echo "${g%,*}"; }

$H start >/dev/null; sleep 0.5
$H run "foot -T m"; sleep 1.5

reset
I drag $((X - 6)) $((Y + HH / 2)) $((X - 66)) $((Y + HH / 2)); sleep 0.6
check "6 px left of the frame: resizes from the left" \
      "$([ "$(size | cut -dx -f1)" -gt "$W" ] && [ "$(pos | cut -d, -f1)" -lt "$X" ] && echo yes || echo "no: $G -> $(geom)")" yes

reset
I drag $((X + W / 2)) $((Y + HH + 6)) $((X + W / 2)) $((Y + HH + 66)); sleep 0.6
check "6 px below the frame: only taller" \
      "$([ "$(size | cut -dx -f2)" -gt "$HH" ] && [ "$(size | cut -dx -f1)" = "$W" ] && echo yes || echo "no: $G -> $(geom)")" yes

reset
I drag $((X + W + 5)) $((Y + HH + 5)) $((X + W + 65)) $((Y + HH + 55)); sleep 0.6
check "outside the bottom right corner: wider and taller" \
      "$([ "$(size | cut -dx -f1)" -gt "$W" ] && [ "$(size | cut -dx -f2)" -gt "$HH" ] && echo yes || echo "no: $G -> $(geom)")" yes

reset
I move $((X + W + 30)) $((Y + HH / 2)) click 3; sleep 0.4
check "30 px away is still the desktop (root menu)" "$($H remote _menu)" open
I key Escape; sleep 0.2

# resizeMargin 0 in init-wayland switches it off
printf 'session.screen0.resizeMargin: 0\n' > /tmp/fbwl-test-config/init-wayland
$H remote Reconfigure >/dev/null; sleep 1
reset
I drag $((X - 6)) $((Y + HH / 2)) $((X - 66)) $((Y + HH / 2)); sleep 0.6
check "resizeMargin 0: next to the frame is desktop" "$(size)" "${W}x${HH}"

$H stop
exit $fail
