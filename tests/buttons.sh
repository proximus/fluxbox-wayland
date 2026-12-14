#!/bin/sh
# buttons.sh - titlebar buttons must work even with "OnTitlebar Mouse1"
# bindings (the stock and the user's keys file have one).
cd "$(dirname "$0")/.."
H=scripts/headless.sh
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
# centre of button $2 of window $1
B() { $H remote "_buttons $1" | awk -F'\t' -v n="$2" '$1==n { split($2,a,/[,x]/); print a[1]+int(a[3]/2), a[2]+int(a[4]/2) }'; }
field() { $H remote _windows | awk -F'\t' -v id="$1" -v f="$2" '$1==id { for (i=1;i<=NF;i++) if (index($i, f"=")==1) print substr($i, length(f)+2) }'; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }

$H start >/dev/null; sleep 0.5
grep -q "^OnTitlebar Mouse1" "$HOME/.fluxbox/keys" 2>/dev/null && echo "keys file binds OnTitlebar Mouse1 (the case that was broken)"
$H run "foot -T b1"; sleep 1.2
$H run "foot -T b2"; sleep 1.2

I move $(B 0 Maximize) click 1; sleep 0.5
check "Maximize button maximizes" "$(field 0 max)" 1
I move $(B 0 Maximize) click 1; sleep 0.5
check "Maximize button restores" "$(field 0 max)" 0

I move $(B 0 Stick) click 1; sleep 0.3
check "Stick button sticks" "$(field 0 ws)" -1
I move $(B 0 Stick) click 1; sleep 0.3
check "Stick button unsticks" "$(field 0 ws)" 1

I move $(B 0 Minimize) click 1; sleep 0.3
check "Minimize button minimizes" "$(field 0 min)" 1
$H remote "Deiconify all" >/dev/null; sleep 0.3

n=$($H remote _windows | wc -l)
I move $(B 1 Close) click 1; sleep 0.8
check "Close button closes" "$($H remote _windows | wc -l)" $((n - 1))

# releasing outside the button cancels, like a real button
I move $(B 0 Maximize) down 1 move 600 600 up 1; sleep 0.3
check "Press on button, release elsewhere does nothing" "$(field 0 max)" 0

# a binding with a modifier still works over a button (Mod1 drag moves)
x0=$($H remote _windows | awk -F'\t' '$1==0 {print $10}')
set -- $(B 0 Maximize)
I keydown Mod1+Alt_L drag $1 $2 $(($1 - 100)) $(($2 + 100)) keyup Mod1+Alt_L; sleep 0.3
check "Mod1 drag over a button moves the window" "$([ "$($H remote _windows | awk -F'\t' '$1==0 {print $10}')" != "$x0" ] && echo moved)" moved

$H stop
exit $fail
