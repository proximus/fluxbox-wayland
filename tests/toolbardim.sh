#!/bin/sh
# toolbardim.sh - OLED: the toolbar dims (towards black) after
# session.screen0.toolbar.dimAfter seconds without the pointer over it, to
# toolbar.dimLevel percent, in a smooth fade; the pointer over it brings it
# back at once; Configuration > Toolbar > Dim when idle.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
tb() { $H remote _toolbar | tr '\t' '\n' | sed -n "s/^$1=//p"; }
# the mean brightness (0..255) of the toolbar on the screen, and the number
# of pixels that are not black
light() {
    . $FBWL_RUN/fbwl-headless.env
    WAYLAND_DISPLAY=$WAYLAND_DISPLAY grim -t ppm $FBWL_RUN/fbwl-tbdim.ppm
    python3 - $FBWL_RUN/fbwl-tbdim.ppm "$(tb geom)" <<'PY'
import sys
data = open(sys.argv[1], 'rb').read(); parts = data.split(maxsplit=4)
W = int(parts[1]); px = parts[4]
xy, wh = sys.argv[2].rsplit(',', 1); x0, y0 = map(int, xy.split(',')); w, h = map(int, wh.split('x'))
tot = lit = 0
for y in range(y0, y0 + h):
    row = px[(y * W + x0) * 3:(y * W + x0 + w) * 3]
    tot += sum(row)
    lit += sum(1 for i in range(0, len(row), 3) if row[i] | row[i + 1] | row[i + 2])
print(round(tot / (w * h * 3)), lit)
PY
}
. tests/lib/wait.sh
. tests/lib/fbwl.sh
CFG=$FBWL_RUN/fbwl-tbdimtest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n  [config] (Configuration)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.keyFile: %s/keys\nsession.screen0.toolbar.visible: true\n' $CFG $CFG > $CFG/init
printf 'session.screen0.toolbar.dimAfter: 2\nsession.screen0.toolbar.dimLevel: 0\n' > $CFG/init-wayland
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
check "the toolbar is there" "$(wait_for 1 tb visible)" 1
I move 400 200
G=$(tb geom); TX=$(echo "$G" | cut -d, -f1); TY=$(echo "$G" | cut -d, -f2)
check "not dimmed at once" "$(tb dim)" 0.00

check "dimmed after dimAfter without the pointer over it" "$(wait_for 1.00 tb dim)" 1.00
set -- $(light)
check "dimLevel 0: black" "$2" 0

I move $((TX + 300)) $((TY + 5))
check "the pointer over it: back" "$(wait_for 0.00 tb dim)" 0.00
set -- $(light); BRIGHT=$1
check "shown again" "$([ "$2" -gt 100 ] && echo yes)" yes

# away again: dims after dimAfter, in a fade (several steps in between)
I move 400 200
sleep 0.5
check "not yet dimmed before dimAfter" "$(tb dim)" 0.00
steps=$(for i in $(seq 1 40); do tb dim; sleep 0.05; done | sort -u | grep -cv '^0.00$\|^1.00$')
check "a fade, not a jump" "$([ "$steps" -ge 4 ] && echo yes || echo "no ($steps)")" yes
check "dimmed again" "$(wait_for 1.00 tb dim)" 1.00

# dimLevel 25: a quarter of the brightness
printf 'session.screen0.toolbar.dimAfter: 2\nsession.screen0.toolbar.dimLevel: 25%%\n' > $CFG/init-wayland
reconfigure
check "dimLevel 25%: the new level" "$(wait_for 0.75 tb dim)" 0.75
set -- $(light)
check "a quarter of the brightness" "$(python3 -c "print(abs($1 / $BRIGHT - 0.25) < 0.05)")" True

# off: back, and stays
printf 'session.screen0.toolbar.dimAfter: 0\n' > $CFG/init-wayland
reconfigure
check "dimAfter 0: not dimmed" "$(wait_for 0.00 tb dim)" 0.00
# over it and away: no dimming afterwards
I move $((TX + 300)) $((TY + 5)); sleep 0.2; I move 400 200; sleep 1.5
check "dimAfter 0: stays" "$(tb dim)" 0.00

# the menu
T=$($H remote _menutree)
check "Configuration > Toolbar > Dim when idle" \
    "$(echo "$T" | grep -A12 'Dim when idle/' | sed 's/^ *//' | grep -E '^(Never|After 10 seconds|Black|25%)$' | tr '\n' ' ')" \
    "Never After 10 seconds Black 25% "

$H stop >/dev/null 2>&1
[ $fail -eq 0 ] && echo "all toolbar dim tests passed"
exit $fail
