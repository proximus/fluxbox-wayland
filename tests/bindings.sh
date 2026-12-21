#!/bin/sh
# bindings.sh - exercises every binding of ~/.fluxbox/keys (the user's keys
# file, which is fluxbox' stock keys file plus a few changes).
cd "$(dirname "$0")/.."
H=scripts/headless.sh
LOG=/tmp/fbwl-headless.log
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
W() { $H remote _windows; }
field() { W | awk -F'\t' -v id="$1" -v f="$2" '$1==id { for (i=1;i<=NF;i++) if (index($i, f"=")==1) print substr($i, length(f)+2) }'; }
geom() { field "$1" geom; }               # x,y,WxH of the frame
gx() { geom "$1" | cut -d, -f1; }
gy() { geom "$1" | cut -d, -f2; }
gw() { geom "$1" | cut -d, -f3 | cut -dx -f1; }
gh() { geom "$1" | cut -dx -f2; }
focused() { W | awk -F'\t' '/focused=1/ {print $1}'; }
top() { $H remote _stack | head -1; }
ws() { $H remote _workspace | head -1 | sed 's/current=\([0-9]*\).*/\1/'; }
count() { W | grep -c .; }
menu() { $H remote _menu; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
changed() { [ "$1" != "$2" ] && echo changed || echo same; }
logmark() { wc -l < "$LOG"; }
logsince() { tail -n +"$(( $1 + 1 ))" "$LOG"; }

# stand-ins for the programs the keys file starts; they record their calls
SHIMS=/tmp/fbwl-shims; rm -rf $SHIMS; mkdir -p $SHIMS/bin
for p in x-terminal-emulator fbrun amixer; do
    printf '#!/bin/sh\necho "%s $*" >> %s/calls\n' "$p" "$SHIMS" > $SHIMS/bin/$p
    chmod +x $SHIMS/bin/$p
done
: > $SHIMS/calls
PATH=$SHIMS/bin:$PATH $H start >/dev/null; sleep 0.5
$H run "foot -T k0"; sleep 1.2
$H run "foot -T k1"; sleep 1.2
# window 1 is focused and on top, window 0 below

# --- keyboard: window commands -----------------------------------------------
w0=$(gw 1); I key Mod1+t; sleep 0.3
check "Mod1 t        ToggleDecor (no decorations)" "$(gw 1)x$(gh 1)" "$(field 1 client)"
I key Mod1+t; sleep 0.3
check "Mod1 t        ToggleDecor (back)" "$(gw 1)" "$w0"

I key Mod1+F11; sleep 0.4
check "Mod1 F11      Fullscreen" "$(field 1 full)" 1
I key Mod1+F11; sleep 0.4
check "Mod1 F11      Fullscreen off" "$(field 1 full)" 0

I key Mod1+F10; sleep 0.4
check "Mod1 F10      Maximize" "$(field 1 max)" 1
I key Mod1+F10; sleep 0.4
check "Mod1 F10      Maximize off" "$(field 1 max)" 0

I key Mod1+F9; sleep 0.3
check "Mod1 F9       Minimize" "$(field 1 min)" 1
$H remote "Deiconify all" >/dev/null; sleep 0.3

I key Mod1+space; sleep 0.3
check "Mod1 space    WindowMenu" "$(menu)" open
I key Escape; sleep 0.2
check "Escape        closes the menu" "$(menu)" closed

$H remote "Focus" >/dev/null
f=$(focused); I key Mod1+Tab; sleep 0.3
check "Mod1 Tab      NextWindow" "$(changed "$f" "$(focused)")" changed
f=$(focused); I key Mod1+Shift+Tab; sleep 0.3
check "Mod1 Shift Tab PrevWindow" "$(changed "$f" "$(focused)")" changed

# --- tabs ------------------------------------------------------------------------
$H run "foot -T k2"; sleep 1.2      # window 2, focused
$H remote "Attach (title=k0|k2)" >/dev/null; sleep 0.4   # one group; k2 (focused last) keeps it
tabwin=$(focused)
check "Attach        two tabs" "$(field "$tabwin" tabs)" 2
t=$(field "$tabwin" title); I key Mod4+Tab; sleep 0.3
check "Mod4 Tab      NextTab" "$(changed "$t" "$(field "$tabwin" title)")" changed
t=$(field "$tabwin" title); I key Mod4+Shift+Tab; sleep 0.3
check "Mod4 Shift Tab PrevTab" "$(changed "$t" "$(field "$tabwin" title)")" changed
I key Mod4+1; sleep 0.3; t1=$(field "$tabwin" title)
I key Mod4+2; sleep 0.3; t2=$(field "$tabwin" title)
check "Mod4 1 / Mod4 2  Tab N" "$(changed "$t1" "$t2")" changed

# OnTitlebar Mouse1 :MacroCmd {Raise} {Focus} {ActivateTab}: click the
# inactive tab of the tabbed window while another window is focused on top
place() { $H remote "ForEach {MacroCmd {MoveTo $2 $3} {ResizeTo $4 $5}} {Matches (title=$(field $1 title))}" >/dev/null; sleep 0.5; }
other=$(W | awk -F'\t' -v t="$tabwin" '$1!=t {print $1; exit}')
place $tabwin 100 100 600 400
place $other 150 150 600 400
$H remote "ForEach {MacroCmd {Raise} {Focus}} {Matches (title=$(field $other title))}" >/dev/null; sleep 0.3
check "(other window focused and on top)" "$(focused)/$(top)" "$other/$other"
before=$(field $tabwin title)
# the inactive tab is the one not shown as title; tabs split the label area
for tx in 160 500; do
    I move $tx 110 click 1; sleep 0.4
    [ "$(field $tabwin title)" != "$before" ] && break
done
check "OnTitlebar Mouse1 Focus" "$(focused)" "$tabwin"
check "OnTitlebar Mouse1 Raise" "$(top)" "$tabwin"
check "OnTitlebar Mouse1 ActivateTab" "$(changed "$before" "$(field $tabwin title)")" changed

# --- workspaces ----------------------------------------------------------------------
I key Control+F2; sleep 0.3; check "Control F2    Workspace 2" "$(ws)" 2
I key Control+F4; sleep 0.3; check "Control F4    Workspace 4" "$(ws)" 4
I key Control+F5; sleep 0.3; check "Control F5    Workspace 5 (only 4 exist: no change)" "$(ws)" 4
I key Control+F1; sleep 0.3; check "Control F1    Workspace 1" "$(ws)" 1
I key Control+Mod1+Right; sleep 0.3; check "Control Mod1 Right NextWorkspace" "$(ws)" 2
I key Control+Mod1+Left; sleep 0.3; check "Control Mod1 Left  PrevWorkspace" "$(ws)" 1

$H remote "Focus" >/dev/null; fw=$(focused)
I key Mod4+Right; sleep 0.3
check "Mod4 Right    SendToNextWorkspace (window)" "$(field "$fw" ws)" 2
check "Mod4 Right    SendToNextWorkspace (stay)" "$(ws)" 1
I key Control+F2; sleep 0.3; $H remote Focus >/dev/null
I key Mod4+Left; sleep 0.3
check "Mod4 Left     SendToPrevWorkspace" "$(field "$fw" ws)" 1
I key Control+F1; sleep 0.3; $H remote "Activate" >/dev/null
$H remote Focus >/dev/null; fw=$(focused)
I key Control+Mod4+Right; sleep 0.3
check "Control Mod4 Right TakeToNextWorkspace (window)" "$(field "$fw" ws)" 2
check "Control Mod4 Right TakeToNextWorkspace (follow)" "$(ws)" 2
I key Control+Mod4+Left; sleep 0.3
check "Control Mod4 Left  TakeToPrevWorkspace" "$(field "$fw" ws)/$(ws)" 1/1
I key Mod4+F3; sleep 0.3
check "Mod4 F3       SendToWorkspace 3" "$(field "$fw" ws)/$(ws)" 3/1
I key Control+F3; sleep 0.3; $H remote Focus >/dev/null
I key Control+Mod4+F1; sleep 0.3
check "Control Mod4 F1 TakeToWorkspace 1" "$(field "$fw" ws)/$(ws)" 1/1

# --- mouse on the desktop ---------------------------------------------------------------
# an empty spot: below the windows, above the toolbar
DX=640; DY=$(( $($H remote _outputs | head -1 | sed 's/.*usable=[0-9]*,[0-9]*,[0-9]*x\([0-9]*\).*/\1/') - 15 ))
$H remote "MacroCmd {Workspace 4}" >/dev/null; sleep 0.3   # empty workspace: the whole screen is desktop
I move $DX $DY click 3; sleep 0.3; check "OnDesktop Mouse3 RootMenu" "$(menu)" open
I move 5 5 click 1; sleep 0.3; check "OnDesktop Mouse1 HideMenus" "$(menu)" closed
I move $DX $DY click 2; sleep 0.3; check "OnDesktop Mouse2 WorkspaceMenu" "$(menu)" open
I key Escape; sleep 0.2
I move $DX $DY scroll -1; sleep 0.3; check "OnDesktop Mouse4 PrevWorkspace" "$(ws)" 3
I scroll 1; sleep 0.3; check "OnDesktop Mouse5 NextWorkspace" "$(ws)" 4
I key Control+F1; sleep 0.3

# --- mouse on the toolbar -------------------------------------------------------------------
TY=$(( DY + 25 ))
f=$(focused); I move 640 $TY scroll 1; sleep 0.3
check "OnToolbar Mouse5 NextWindow" "$(changed "$f" "$(focused)")" changed
f=$(focused); I move 640 $TY scroll -1; sleep 0.3
check "OnToolbar Mouse4 PrevWindow" "$(changed "$f" "$(focused)")" changed

# --- mouse on windows ------------------------------------------------------------------------------
$H remote "Focus" >/dev/null; t=$(focused)
cx=$(( $(gx $t) + 100 )); cy=$(( $(gy $t) + 100 ))
x0=$(gx $t)
I keydown Mod1+Alt_L drag $cx $cy $((cx + 40)) $((cy + 30)) keyup Mod1+Alt_L; sleep 0.3
check "OnWindow Mod1 Mouse1 move" "$(( $(gx $t) - x0 ))" 40

# resizing needs the window fully on screen: give it a known geometry
place() { $H remote "ForEach {MacroCmd {MoveTo $2 $3} {ResizeTo $4 $5}} {Matches (title=$(field $1 title))}" >/dev/null; sleep 0.5; }
place $t 100 80 600 450
cx=$(( $(gx $t) + $(gw $t) - 30 )); cy=$(( $(gy $t) + $(gh $t) - 30 ))
w0=$(gw $t); h0=$(gh $t)
I keydown Mod1+Alt_L drag $cx $cy $((cx + 50)) $((cy + 40)) 3 keyup Mod1+Alt_L; sleep 0.5
check "OnWindow Mod1 Mouse3 resize (NearestCorner)" "$(changed "$w0" "$(gw $t)")/$(changed "$h0" "$(gh $t)")" changed/changed

# Mod1 Mouse2 lowers the window under the pointer; OnTitlebar Mouse2 too
$H remote "Raise" >/dev/null; sleep 0.2
check "(window is on top)" "$(top)" "$t"
I keydown Mod1+Alt_L move $(( $(gx $t) + 100 )) $(( $(gy $t) + 100 )) click 2 keyup Mod1+Alt_L; sleep 0.3
check "OnWindow Mod1 Mouse2 Lower" "$(changed "$t" "$(top)")" changed
$H remote "Raise" >/dev/null; sleep 0.2
I move $(( $(gx $t) + 60 )) $(( $(gy $t) + 10 )) click 2; sleep 0.3
check "OnTitlebar Mouse2 Lower" "$(changed "$t" "$(top)")" changed

I move $(( $(gx $t) + 60 )) $(( $(gy $t) + 10 )) click 3; sleep 0.3
check "OnTitlebar Mouse3 WindowMenu" "$(menu)" open
I key Escape; sleep 0.2

$H remote "Raise" >/dev/null; sleep 0.2
x0=$(gx $t); y0=$(gy $t)
I drag $(( x0 + 60 )) $(( y0 + 10 )) $(( x0 + 90 )) $(( y0 + 30 )); sleep 0.3
check "OnTitlebar Move1 StartMoving" "$(( $(gx $t) - x0 )),$(( $(gy $t) - y0 ))" "30,20"

$H remote "Focus" >/dev/null
I move $(( $(gx $t) + 60 )) $(( $(gy $t) + 10 )) dclick 1; sleep 0.4
check "OnTitlebar Double Mouse1 Shade" "$(field $t shaded)" 1
I dclick 1; sleep 0.4
check "OnTitlebar Double Mouse1 Shade off" "$(field $t shaded)" 0

# handle (OnWindowBorder) and grips
# the stock keys move the window, many users (and the built-in keys of
# fluxbox-wayland) resize from the nearest edge instead
place $t 100 80 600 450
x0=$(gx $t); h0=$(gh $t); hy=$(( $(gy $t) + $(gh $t) - 3 ))
I drag $(( x0 + $(gw $t) / 2 )) $hy $(( x0 + $(gw $t) / 2 + 25 )) $(( hy + 30 )); sleep 0.5
if grep -qE "^OnWindowBorder Move1 :StartResizing Nearest(Corner)?(OrEdge|Edge)" "$HOME/.fluxbox/keys"; then
    check "OnWindowBorder Move1 StartResizing (middle of the handle: height only)" "$(( $(gx $t) - x0 ))/$(changed "$h0" "$(gh $t)")" "0/changed"
else
    check "OnWindowBorder Move1 StartMoving (handle)" "$(( $(gx $t) - x0 ))" 25
fi
place $t 100 80 600 450
w0=$(gw $t); x0=$(gx $t); hy=$(( $(gy $t) + $(gh $t) - 3 ))
I drag $(( x0 + $(gw $t) - 6 )) $hy $(( x0 + $(gw $t) - 6 + 40 )) $(( hy + 30 )); sleep 0.5
check "OnRightGrip Move1 StartResizing bottomright" "$(changed "$w0" "$(gw $t)")/$(( $(gx $t) - x0 ))" "changed/0"
place $t 300 80 600 450
w0=$(gw $t); x0=$(gx $t); hy=$(( $(gy $t) + $(gh $t) - 3 ))
I drag $(( x0 + 6 )) $hy $(( x0 + 6 - 40 )) $(( hy + 30 )); sleep 0.5
check "OnLeftGrip Move1 StartResizing bottomleft" "$(changed "$w0" "$(gw $t)")/$(changed "$x0" "$(gx $t)")" "changed/changed"

# OnTitlebar Control Mouse1: tab the window into another one
o=$(W | awk -F'\t' -v t="$t" '$1!=t && /ws=1/ {print $1; exit}')
place $t 50 60 400 300
place $o 700 300 400 300
# the dragged titlebar spot may be one tab of a tabbed window: then only that
# tab moves. Either way the target window gains a tab.
ot=$(field $o title); otabs=$(field $o tabs)
$H remote "Raise" >/dev/null
I keydown Control+Control_L drag $(( $(gx $t) + 60 )) $(( $(gy $t) + 10 )) $(( $(gx $o) + 30 )) $(( $(gy $o) + 60 )) keyup Control+Control_L; sleep 0.5
newtabs=$(W | awk -F'\t' -v n="$((otabs + 1))" '{ for (i=1;i<=NF;i++) if ($i == "tabs=" n) c++ } END { print c+0 }')
check "OnTitlebar Control Mouse1 StartTabbing (target gained a tab)" "$([ "$newtabs" -ge 1 ] && echo yes || echo no)" yes

# --- programs ------------------------------------------------------------------------------------------
I key Mod1+F1; sleep 0.8
check "Mod1 F1       Exec x-terminal-emulator" "$(grep -c '^x-terminal-emulator $' $SHIMS/calls)" 1
I key Mod1+F2; sleep 0.8
# fbrun is the built-in run dialog (the X11 program is not started)
check "Mod1 F2       Exec fbrun: the run dialog" "$($H remote _dialog | cut -f1-2)" "$(printf 'open\ttitle=Run')"
check "              not the X11 fbrun" "$(grep -c '^fbrun' $SHIMS/calls)" 0
I key Escape; sleep 0.3
I keycode 176; sleep 0.5
check "176           Exec amixer sset Master,0 1+" "$(grep -c '^amixer sset Master,0 1+$' $SHIMS/calls)" 1
I keycode 174; sleep 0.5
check "174           Exec amixer sset Master,0 1-" "$(grep -c '^amixer sset Master,0 1-$' $SHIMS/calls)" 1
I keycode 160; sleep 0.5
check "160           Exec amixer sset Master,0 toggle" "$(grep -c '^amixer sset Master,0 toggle$' $SHIMS/calls)" 1

# --- killing and closing -------------------------------------------------------------------------------
$H run "foot -T victim"; sleep 1.2
n=$(count); I key Mod1+F5; sleep 0.8
check "Mod1 F5       Kill" "$(count)" $(( n - 1 ))
$H run "foot -T victim2"; sleep 1.2
n=$(count); I key Mod1+F4; sleep 0.8
check "Mod1 F4       Close" "$(count)" $(( n - 1 ))

I key Control+Mod1+Delete; sleep 1.5
check "Control Mod1 Delete Exit" "$(pgrep -f 'build[^ ]*/fluxbox-wayland -d' >/dev/null && echo running || echo exited)" exited
grep -E "Assertion|Aborted|AddressSanitizer|runtime error" "$LOG" | head -3
exit $fail
