#!/bin/sh
# x11focus.sh - X11 clients that request activation on every focus-in
# (Chromium/CEF, e.g. Steam) must not end up in a focus loop.
# Needs a working XWayland (skipped otherwise).
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }

$H start >/dev/null; sleep 0.5
. /tmp/fbwl-headless.env
DISPLAY=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' /tmp/fbwl-headless.log | head -1)
export WAYLAND_DISPLAY DISPLAY
if ! DISPLAY=$DISPLAY timeout 10 sh -c 'xdpyinfo >/dev/null 2>&1 || xwininfo -root >/dev/null 2>&1'; then
    echo "skip XWayland not usable here"
    $H stop; exit 0
fi
$H run foot; sleep 1.2
out=$(timeout 20 ./$B/tests/x11-focusloop 4)
echo "     $out"
n=$(echo "$out" | sed 's/focus-in events: \([0-9]*\).*/\1/')
check "Chromium-like X11 client: no focus loop (focus-in events in 4 s)" "$([ "${n:-999}" -le 5 ] && echo few || echo "loop: $n")" few
check "it got focus at all" "$([ "${n:-0}" -ge 1 ] && echo yes || echo no)" yes
$H stop
exit $fail
