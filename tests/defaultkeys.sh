#!/bin/sh
# defaultkeys.sh - the built-in keys (used without ~/.fluxbox/keys) load
# without errors and behave like fluxbox' stock keys file.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
ws() { $H remote _workspace | head -1 | sed 's/current=\([0-9]*\).*/\1/'; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
# a terminal: shown (it has the focus then)
term() { $H run "foot -T $1"; wait_for "$1" focused_title >/dev/null; }
# input is done when fbwl-input returns (it waits for the compositor); a
# frame changes when its program has drawn the new size (drawn). gap:
# longer than session.doubleClickInterval (250 ms), so a drag's press is
# not taken for a double click with the one before
gap() { sleep 0.3; }
logged() { grep -c "$1" $FBWL_RUN/fbwl-headless.log; }

CFG=$FBWL_RUN/fbwl-defaultkeys
rm -rf $CFG; mkdir -p $CFG
printf 'session.keyFile: %s/no-such-keys-file\nsession.screen0.workspaces: 4\n' $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
# headless.sh copies ~/.fluxbox and passes its own -rc first; ours comes later and wins
check "built-in keys used" "$(wait_for 1 logged 'not found, using defaults')" 1
check "built-in keys parse without errors" "$(grep -c '\] keys:' $FBWL_RUN/fbwl-headless.log)" 0

I move 640 400 scroll 1
check "OnDesktop Mouse5 NextWorkspace (as in fluxbox)" "$(ws)" 2
I scroll -1
check "OnDesktop Mouse4 PrevWorkspace (as in fluxbox)" "$(ws)" 1
I key Control+F4
check "Control F4 Workspace 4" "$(ws)" 4
I key Control+F1

term d0
term d1
$H remote "Attach (title=d0|d1)" >/dev/null; drawn   # one tab group
t=$($H remote _windows | awk -F'\t' '/focused=1/ {print $14}')
I key Mod4+1; drawn; a=$($H remote _windows | awk -F'\t' '/focused=1/ {print $14}')
I key Mod4+2; drawn; b=$($H remote _windows | awk -F'\t' '/focused=1/ {print $14}')
check "Mod4 1 / Mod4 2 Tab N" "$([ "$a" != "$b" ] && echo switched || echo same)" switched

# OnWindowBorder Move1 resizes from the nearest edge
$H remote "MacroCmd {MoveTo 200 100} {ResizeTo 500 400}" >/dev/null; drawn
G=$($H remote _windows | awk -F'\t' '/focused=1/ {print $10}' | sed 's/geom=//')
X=${G%%,*}; R=${G#*,}; Y=${R%%,*}; S=${G##*,}; W=${S%x*}; HH=${S#*x}
I drag $((X + W / 2)) $((Y + HH - 3)) $((X + W / 2)) $((Y + HH - 3 + 60)); drawn
G2=$($H remote _windows | awk -F'\t' '/focused=1/ {print $10}' | sed 's/geom=//')
check "OnWindowBorder Move1 NearestCornerOrEdge (middle of the handle: taller, not moved)" \
      "$([ "${G2%%x*}" = "${G%%x*}" ] && [ "${G2##*x}" -gt "$HH" ] && echo yes || echo "no: $G -> $G2")" yes
# near the bottom right corner both width and height change
G=$($H remote _windows | awk -F'\t' '/focused=1/ {print $10}' | sed 's/geom=//')
X=${G%%,*}; R=${G#*,}; Y=${R%%,*}; S=${G##*,}; W=${S%x*}; HH=${S#*x}
gap; I drag $((X + W - 25)) $((Y + HH - 3)) $((X + W - 25 + 50)) $((Y + HH - 3 + 40)); drawn
G3=$($H remote _windows | awk -F'\t' '/focused=1/ {print $10}' | sed 's/geom=//')
S3=${G3##*,}
check "OnWindowBorder Move1 NearestCornerOrEdge (near the corner: wider and taller)" \
      "$([ "${S3%x*}" -gt "$W" ] && [ "${S3#*x}" -gt "$HH" ] && echo yes || echo "no: $G -> $G3")" yes
$H stop
exit $fail
