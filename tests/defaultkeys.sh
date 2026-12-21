#!/bin/sh
# defaultkeys.sh - the built-in keys (used without ~/.fluxbox/keys) load
# without errors and behave like fluxbox' stock keys file.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
ws() { $H remote _workspace | head -1 | sed 's/current=\([0-9]*\).*/\1/'; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }

CFG=/tmp/fbwl-defaultkeys
rm -rf $CFG; mkdir -p $CFG
printf 'session.keyFile: %s/no-such-keys-file\nsession.screen0.workspaces: 4\n' $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
# headless.sh copies ~/.fluxbox and passes its own -rc first; ours comes later and wins
sleep 0.5
check "built-in keys used" "$(grep -c 'not found, using defaults' /tmp/fbwl-headless.log)" 1
check "built-in keys parse without errors" "$(grep -c '\] keys:' /tmp/fbwl-headless.log)" 0

I move 640 400 scroll 1; sleep 0.3
check "OnDesktop Mouse5 NextWorkspace (as in fluxbox)" "$(ws)" 2
I scroll -1; sleep 0.3
check "OnDesktop Mouse4 PrevWorkspace (as in fluxbox)" "$(ws)" 1
I key Control+F4; sleep 0.3
check "Control F4 Workspace 4" "$(ws)" 4
I key Control+F1; sleep 0.3

$H run "foot -T d0"; sleep 1.2
$H run "foot -T d1"; sleep 1.2
$H remote "Attach (title=d0|d1)" >/dev/null; sleep 0.4   # one tab group
t=$($H remote _windows | awk -F'\t' '/focused=1/ {print $14}')
I key Mod4+1; sleep 0.3; a=$($H remote _windows | awk -F'\t' '/focused=1/ {print $14}')
I key Mod4+2; sleep 0.3; b=$($H remote _windows | awk -F'\t' '/focused=1/ {print $14}')
check "Mod4 1 / Mod4 2 Tab N" "$([ "$a" != "$b" ] && echo switched || echo same)" switched

# OnWindowBorder Move1 resizes from the nearest edge
$H remote "MacroCmd {MoveTo 200 100} {ResizeTo 500 400}" >/dev/null; sleep 0.5
G=$($H remote _windows | awk -F'\t' '/focused=1/ {print $10}' | sed 's/geom=//')
X=${G%%,*}; R=${G#*,}; Y=${R%%,*}; S=${G##*,}; W=${S%x*}; HH=${S#*x}
I drag $((X + W / 2)) $((Y + HH - 3)) $((X + W / 2)) $((Y + HH - 3 + 60)); sleep 0.6
G2=$($H remote _windows | awk -F'\t' '/focused=1/ {print $10}' | sed 's/geom=//')
check "OnWindowBorder Move1 NearestCornerOrEdge (middle of the handle: taller, not moved)" \
      "$([ "${G2%%x*}" = "${G%%x*}" ] && [ "${G2##*x}" -gt "$HH" ] && echo yes || echo "no: $G -> $G2")" yes
# near the bottom right corner both width and height change
G=$($H remote _windows | awk -F'\t' '/focused=1/ {print $10}' | sed 's/geom=//')
X=${G%%,*}; R=${G#*,}; Y=${R%%,*}; S=${G##*,}; W=${S%x*}; HH=${S#*x}
I drag $((X + W - 25)) $((Y + HH - 3)) $((X + W - 25 + 50)) $((Y + HH - 3 + 40)); sleep 0.6
G3=$($H remote _windows | awk -F'\t' '/focused=1/ {print $10}' | sed 's/geom=//')
S3=${G3##*,}
check "OnWindowBorder Move1 NearestCornerOrEdge (near the corner: wider and taller)" \
      "$([ "${S3%x*}" -gt "$W" ] && [ "${S3#*x}" -gt "$HH" ] && echo yes || echo "no: $G -> $G3")" yes
$H stop
exit $fail
