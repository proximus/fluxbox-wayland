#!/bin/sh
# buttons.sh - titlebar buttons must work even with "OnTitlebar Mouse1"
# bindings (the stock and the user's keys file have one).
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
# centre of button $2 of window $1
B() { $H remote "_buttons $1" | awk -F'\t' -v n="$2" '$1==n { split($2,a,/[,x]/); print a[1]+int(a[3]/2), a[2]+int(a[4]/2) }'; }
field() { $H remote _windows | awk -F'\t' -v id="$1" -v f="$2" '$1==id { for (i=1;i<=NF;i++) if (index($i, f"=")==1) print substr($i, length(f)+2) }'; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
# a terminal: shown (it has the focus then)
term() { $H run "foot -T $1"; wait_for "$1" focused_title >/dev/null; }
# a click on a button: done when fbwl-input returns (it waits for the
# compositor); a frame changes when its program has drawn the new size
# (drawn). gap: longer than session.doubleClickInterval (250 ms) after a
# click of the same button, so the next press is not a double click.
gap() { sleep 0.3; }
press() { gap; I move $(B 0 "$1") click 1; drawn; }

$H start >/dev/null
grep -q "^OnTitlebar Mouse1" "$HOME/.fluxbox/keys" 2>/dev/null && echo "keys file binds OnTitlebar Mouse1 (the case that was broken)"
term b1
term b2; drawn

press Maximize
check "Maximize button maximizes" "$(field 0 max)" 1
press Maximize
check "Maximize button restores" "$(field 0 max)" 0

press Stick
check "Stick button sticks" "$(field 0 ws)" -1
press Stick
check "Stick button unsticks" "$(field 0 ws)" 1

press Minimize
check "Minimize button minimizes" "$(field 0 min)" 1
$H remote "Deiconify all" >/dev/null; drawn

# the program closes its window when it is asked to
windows() { $H remote _windows | wc -l; }
n=$(windows)
gap; I move $(B 1 Close) click 1
check "Close button closes" "$(wait_for $((n - 1)) windows)" $((n - 1))

# releasing outside the button cancels, like a real button
gap; I move $(B 0 Maximize) down 1 move 600 600 up 1; drawn
check "Press on button, release elsewhere does nothing" "$(field 0 max)" 0

# a binding with a modifier still works over a button (Mod1 drag moves)
x0=$($H remote _windows | awk -F'\t' '$1==0 {print $10}')
set -- $(B 0 Maximize)
gap; I keydown Mod1+Alt_L drag $1 $2 $(($1 - 100)) $(($2 + 100)) keyup Mod1+Alt_L
check "Mod1 drag over a button moves the window" "$([ "$($H remote _windows | awk -F'\t' '$1==0 {print $10}')" != "$x0" ] && echo moved)" moved

$H stop
exit $fail
