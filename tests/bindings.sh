#!/bin/sh
# bindings.sh - exercises every binding of ~/.fluxbox/keys (the user's keys
# file, which is fluxbox' stock keys file plus a few changes).
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
LOG=$FBWL_RUN/fbwl-headless.log
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
W() { $H remote _windows; }
field() { W | awk -F'\t' -v id="$1" -v f="$2" '$1==id { for (i=1;i<=NF;i++) if (index($i, f"=")==1) print substr($i, length(f)+2) }'; }
geom() { field "$1" geom; }               # x,y,WxH of the frame
gx() { geom "$1" | cut -d, -f1; }
gy() { geom "$1" | cut -d, -f2; }
gw() { geom "$1" | cut -d, -f3 | cut -dx -f1; }
gh() { geom "$1" | cut -dx -f2; }
pos() { geom "$1" | cut -d, -f1,2; }
focused() { W | awk -F'\t' '/focused=1/ {print $1}'; }
top() { $H remote _stack | head -1; }
ws() { $H remote _workspace | head -1 | sed 's/current=\([0-9]*\).*/\1/'; }
count() { W | grep -c .; }
menu() { $H remote _menu; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
changed() { [ "$1" != "$2" ] && echo changed || echo same; }
# differs OLD CMD...: "changed" once CMD prints something else than OLD
differs() { _old=$1; shift; changed "$_old" "$("$@")"; }
# yes when the window titled $1 is there and focused
focused_title() { W | awk -F'\t' -v t="title=$1" '/focused=1/ { for (i=1;i<=NF;i++) if ($i==t) print "yes" }'; }
# a new foot window, focused
open_foot() { $H run "foot -T $1"; wait_for yes focused_title "$1" >/dev/null; }
calls() { grep -c "$1" $SHIMS/calls; }
# gap: longer than session.doubleClickInterval (250 ms) after a click of
# the same button, so the next press is not taken for a double click
gap() { sleep 0.3; }
logmark() { wc -l < "$LOG"; }
logsince() { tail -n +"$(( $1 + 1 ))" "$LOG"; }

# stand-ins for the programs the keys file starts; they record their calls
SHIMS=$FBWL_RUN/fbwl-shims; rm -rf $SHIMS; mkdir -p $SHIMS/bin
for p in x-terminal-emulator fbrun amixer; do
    printf '#!/bin/sh\necho "%s $*" >> %s/calls\n' "$p" "$SHIMS" > $SHIMS/bin/$p
    chmod +x $SHIMS/bin/$p
done
: > $SHIMS/calls
PATH=$SHIMS/bin:$PATH $H start >/dev/null
open_foot k0
open_foot k1
# window 1 is focused and on top, window 0 below

# --- keyboard: window commands -----------------------------------------------
# the frame as large as the client: no decorations
decor_off() { [ "$(gw 1)x$(gh 1)" = "$(field 1 client)" ] && echo none || echo "frame $(gw 1)x$(gh 1), client $(field 1 client)"; }
w0=$(gw 1); I key Mod1+t
check "Mod1 t        ToggleDecor (no decorations)" "$(wait_for none decor_off)" none
I key Mod1+t
check "Mod1 t        ToggleDecor (back)" "$(wait_for "$w0" gw 1)" "$w0"

I key Mod1+F11
check "Mod1 F11      Fullscreen" "$(wait_for 1 field 1 full)" 1
I key Mod1+F11
check "Mod1 F11      Fullscreen off" "$(wait_for 0 field 1 full)" 0

I key Mod1+F10
check "Mod1 F10      Maximize" "$(wait_for 1 field 1 max)" 1
I key Mod1+F10
check "Mod1 F10      Maximize off" "$(wait_for 0 field 1 max)" 0

I key Mod1+F9
check "Mod1 F9       Minimize" "$(wait_for 1 field 1 min)" 1
$H remote "Deiconify all" >/dev/null
wait_for 0 field 1 min >/dev/null

I key Mod1+space
check "Mod1 space    WindowMenu" "$(wait_for open menu)" open
I key Escape
check "Escape        closes the menu" "$(wait_for closed menu)" closed

$H remote "Focus" >/dev/null
f=$(focused); I key Mod1+Tab
check "Mod1 Tab      NextWindow" "$(wait_for changed differs "$f" focused)" changed
f=$(focused); I key Mod1+Shift+Tab
check "Mod1 Shift Tab PrevWindow" "$(wait_for changed differs "$f" focused)" changed

# --- tabs ------------------------------------------------------------------------
open_foot k2                        # window 2, focused
tabs_of_focused() { field "$(focused)" tabs; }
$H remote "Attach (title=k0|k2)" >/dev/null   # one group; k2 (focused last) keeps it
wait_for 2 tabs_of_focused >/dev/null
tabwin=$(focused)
check "Attach        two tabs" "$(field "$tabwin" tabs)" 2
t=$(field "$tabwin" title); I key Mod4+Tab
check "Mod4 Tab      NextTab" "$(wait_for changed differs "$t" field "$tabwin" title)" changed
t=$(field "$tabwin" title); I key Mod4+Shift+Tab
check "Mod4 Shift Tab PrevTab" "$(wait_for changed differs "$t" field "$tabwin" title)" changed
# Tab N: the shown tab is handled when fbwl-input returns
I key Mod4+1; t1=$(field "$tabwin" title)
I key Mod4+2; t2=$(field "$tabwin" title)
check "Mod4 1 / Mod4 2  Tab N" "$(changed "$t1" "$t2")" changed

# OnTitlebar Mouse1 :MacroCmd {Raise} {Focus} {ActivateTab}: click the
# inactive tab of the tabbed window while another window is focused on top
place() { $H remote "ForEach {MacroCmd {MoveTo $2 $3} {ResizeTo $4 $5}} {Matches (title=$(field $1 title))}" >/dev/null; wait_for "$2,$3" pos $1 >/dev/null; }
other=$(W | awk -F'\t' -v t="$tabwin" '$1!=t {print $1; exit}')
place $tabwin 100 100 600 400
place $other 150 150 600 400
focused_top() { echo "$(focused)/$(top)"; }
$H remote "ForEach {MacroCmd {Raise} {Focus}} {Matches (title=$(field $other title))}" >/dev/null
check "(other window focused and on top)" "$(wait_for "$other/$other" focused_top)" "$other/$other"
before=$(field $tabwin title)
# the inactive tab is the one not shown as title; tabs split the label area
# (a click is handled when fbwl-input returns)
for tx in 160 500; do
    I move $tx 110 click 1
    [ "$(field $tabwin title)" != "$before" ] && break
    gap
done
check "OnTitlebar Mouse1 Focus" "$(focused)" "$tabwin"
check "OnTitlebar Mouse1 Raise" "$(top)" "$tabwin"
check "OnTitlebar Mouse1 ActivateTab" "$(changed "$before" "$(field $tabwin title)")" changed

# --- workspaces ----------------------------------------------------------------------
I key Control+F2; check "Control F2    Workspace 2" "$(wait_for 2 ws)" 2
I key Control+F4; check "Control F4    Workspace 4" "$(wait_for 4 ws)" 4
# handled when fbwl-input returns: a switch would have happened
I key Control+F5; check "Control F5    Workspace 5 (only 4 exist: no change)" "$(ws)" 4
I key Control+F1; check "Control F1    Workspace 1" "$(wait_for 1 ws)" 1
I key Control+Mod1+Right; check "Control Mod1 Right NextWorkspace" "$(wait_for 2 ws)" 2
I key Control+Mod1+Left; check "Control Mod1 Left  PrevWorkspace" "$(wait_for 1 ws)" 1

$H remote "Focus" >/dev/null; fw=$(focused)
I key Mod4+Right
check "Mod4 Right    SendToNextWorkspace (window)" "$(wait_for 2 field "$fw" ws)" 2
check "Mod4 Right    SendToNextWorkspace (stay)" "$(ws)" 1
I key Control+F2; wait_for 2 ws >/dev/null; $H remote Focus >/dev/null
I key Mod4+Left
check "Mod4 Left     SendToPrevWorkspace" "$(wait_for 1 field "$fw" ws)" 1
I key Control+F1; wait_for 1 ws >/dev/null; $H remote "Activate" >/dev/null
$H remote Focus >/dev/null; fw=$(focused)
win_and_ws() { echo "$(field "$fw" ws)/$(ws)"; }
I key Control+Mod4+Right
check "Control Mod4 Right TakeToNextWorkspace (window)" "$(wait_for 2 field "$fw" ws)" 2
check "Control Mod4 Right TakeToNextWorkspace (follow)" "$(wait_for 2 ws)" 2
I key Control+Mod4+Left
check "Control Mod4 Left  TakeToPrevWorkspace" "$(wait_for 1/1 win_and_ws)" 1/1
I key Mod4+F3
check "Mod4 F3       SendToWorkspace 3" "$(wait_for 3/1 win_and_ws)" 3/1
I key Control+F3; wait_for 3 ws >/dev/null; $H remote Focus >/dev/null
I key Control+Mod4+F1
check "Control Mod4 F1 TakeToWorkspace 1" "$(wait_for 1/1 win_and_ws)" 1/1

# --- mouse on the desktop ---------------------------------------------------------------
# an empty spot: below the windows, above the toolbar
DX=640; DY=$(( $($H remote _outputs | head -1 | sed 's/.*usable=[0-9]*,[0-9]*,[0-9]*x\([0-9]*\).*/\1/') - 15 ))
$H remote "MacroCmd {Workspace 4}" >/dev/null   # empty workspace: the whole screen is desktop
wait_for 4 ws >/dev/null
I move $DX $DY click 3; check "OnDesktop Mouse3 RootMenu" "$(wait_for open menu)" open
I move 5 5 click 1; check "OnDesktop Mouse1 HideMenus" "$(wait_for closed menu)" closed
I move $DX $DY click 2; check "OnDesktop Mouse2 WorkspaceMenu" "$(wait_for open menu)" open
I key Escape; wait_for closed menu >/dev/null
I move $DX $DY scroll -1; check "OnDesktop Mouse4 PrevWorkspace" "$(wait_for 3 ws)" 3
I scroll 1; check "OnDesktop Mouse5 NextWorkspace" "$(wait_for 4 ws)" 4
I key Control+F1; wait_for 1 ws >/dev/null

# --- mouse on the toolbar -------------------------------------------------------------------
TY=$(( DY + 25 ))
f=$(focused); I move 640 $TY scroll 1
check "OnToolbar Mouse5 NextWindow" "$(wait_for changed differs "$f" focused)" changed
f=$(focused); I move 640 $TY scroll -1
check "OnToolbar Mouse4 PrevWindow" "$(wait_for changed differs "$f" focused)" changed

# --- mouse on windows ------------------------------------------------------------------------------
$H remote "Focus" >/dev/null; t=$(focused)
cx=$(( $(gx $t) + 100 )); cy=$(( $(gy $t) + 100 ))
x0=$(gx $t)
moved_x() { echo $(( $(gx $t) - x0 )); }
I keydown Mod1+Alt_L drag $cx $cy $((cx + 40)) $((cy + 30)) keyup Mod1+Alt_L
check "OnWindow Mod1 Mouse1 move" "$(wait_for 40 moved_x)" 40

# resizing needs the window fully on screen: give it a known geometry
place $t 100 80 600 450
cx=$(( $(gx $t) + $(gw $t) - 30 )); cy=$(( $(gy $t) + $(gh $t) - 30 ))
w0=$(gw $t); h0=$(gh $t)
size_changed() { echo "$(changed "$w0" "$(gw $t)")/$(changed "$h0" "$(gh $t)")"; }
I keydown Mod1+Alt_L drag $cx $cy $((cx + 50)) $((cy + 40)) 3 keyup Mod1+Alt_L
check "OnWindow Mod1 Mouse3 resize (NearestCorner)" "$(wait_for changed/changed size_changed)" changed/changed

# Mod1 Mouse2 lowers the window under the pointer; OnTitlebar Mouse2 too
$H remote "Raise" >/dev/null
check "(window is on top)" "$(wait_for "$t" top)" "$t"
I keydown Mod1+Alt_L move $(( $(gx $t) + 100 )) $(( $(gy $t) + 100 )) click 2 keyup Mod1+Alt_L
check "OnWindow Mod1 Mouse2 Lower" "$(wait_for changed differs "$t" top)" changed
$H remote "Raise" >/dev/null; wait_for "$t" top >/dev/null
gap; I move $(( $(gx $t) + 60 )) $(( $(gy $t) + 10 )) click 2
check "OnTitlebar Mouse2 Lower" "$(wait_for changed differs "$t" top)" changed

gap; I move $(( $(gx $t) + 60 )) $(( $(gy $t) + 10 )) click 3
check "OnTitlebar Mouse3 WindowMenu" "$(wait_for open menu)" open
I key Escape; wait_for closed menu >/dev/null

$H remote "Raise" >/dev/null; wait_for "$t" top >/dev/null
x0=$(gx $t); y0=$(gy $t)
moved_xy() { echo "$(( $(gx $t) - x0 )),$(( $(gy $t) - y0 ))"; }
I drag $(( x0 + 60 )) $(( y0 + 10 )) $(( x0 + 90 )) $(( y0 + 30 ))
check "OnTitlebar Move1 StartMoving" "$(wait_for 30,20 moved_xy)" "30,20"

$H remote "Focus" >/dev/null
gap; I move $(( $(gx $t) + 60 )) $(( $(gy $t) + 10 )) dclick 1
check "OnTitlebar Double Mouse1 Shade" "$(wait_for 1 field $t shaded)" 1
gap; I dclick 1
check "OnTitlebar Double Mouse1 Shade off" "$(wait_for 0 field $t shaded)" 0

# handle (OnWindowBorder) and grips
# the stock keys move the window, many users (and the built-in keys of
# fluxbox-wayland) resize from the nearest edge instead
place $t 100 80 600 450
x0=$(gx $t); h0=$(gh $t); hy=$(( $(gy $t) + $(gh $t) - 3 ))
handle_resized() { echo "$(( $(gx $t) - x0 ))/$(changed "$h0" "$(gh $t)")"; }
gap; I drag $(( x0 + $(gw $t) / 2 )) $hy $(( x0 + $(gw $t) / 2 + 25 )) $(( hy + 30 ))
if grep -qE "^OnWindowBorder Move1 :StartResizing Nearest(Corner)?(OrEdge|Edge)" "$HOME/.fluxbox/keys"; then
    check "OnWindowBorder Move1 StartResizing (middle of the handle: height only)" "$(wait_for 0/changed handle_resized)" "0/changed"
else
    check "OnWindowBorder Move1 StartMoving (handle)" "$(wait_for 25 moved_x)" 25
fi
place $t 100 80 600 450
w0=$(gw $t); x0=$(gx $t); hy=$(( $(gy $t) + $(gh $t) - 3 ))
right_grip() { echo "$(changed "$w0" "$(gw $t)")/$(( $(gx $t) - x0 ))"; }
gap; I drag $(( x0 + $(gw $t) - 6 )) $hy $(( x0 + $(gw $t) - 6 + 40 )) $(( hy + 30 ))
check "OnRightGrip Move1 StartResizing bottomright" "$(wait_for changed/0 right_grip)" "changed/0"
place $t 300 80 600 450
w0=$(gw $t); x0=$(gx $t); hy=$(( $(gy $t) + $(gh $t) - 3 ))
left_grip() { echo "$(changed "$w0" "$(gw $t)")/$(changed "$x0" "$(gx $t)")"; }
gap; I drag $(( x0 + 6 )) $hy $(( x0 + 6 - 40 )) $(( hy + 30 ))
check "OnLeftGrip Move1 StartResizing bottomleft" "$(wait_for changed/changed left_grip)" "changed/changed"

# OnTitlebar Control Mouse1: tab the window into another one
o=$(W | awk -F'\t' -v t="$t" '$1!=t && /ws=1/ {print $1; exit}')
place $t 50 60 400 300
place $o 700 300 400 300
# the dragged titlebar spot may be one tab of a tabbed window: then only that
# tab moves. Either way the target window gains a tab.
ot=$(field $o title); otabs=$(field $o tabs)
gained_tab() { W | awk -F'\t' -v n="$((otabs + 1))" '{ for (i=1;i<=NF;i++) if ($i == "tabs=" n) c++ } END { print (c > 0) ? "yes" : "no" }'; }
$H remote "Raise" >/dev/null
gap; I keydown Control+Control_L drag $(( $(gx $t) + 60 )) $(( $(gy $t) + 10 )) $(( $(gx $o) + 30 )) $(( $(gy $o) + 60 )) keyup Control+Control_L
check "OnTitlebar Control Mouse1 StartTabbing (target gained a tab)" "$(wait_for yes gained_tab)" yes

# --- programs ------------------------------------------------------------------------------------------
dialog_open() { $H remote _dialog | cut -f1-2; }
I key Mod1+F1
check "Mod1 F1       Exec x-terminal-emulator" "$(wait_for 1 calls '^x-terminal-emulator $')" 1
I key Mod1+F2
# fbrun is the built-in run dialog (the X11 program is not started)
check "Mod1 F2       Exec fbrun: the run dialog" "$(wait_for "$(printf 'open\ttitle=Run')" dialog_open)" "$(printf 'open\ttitle=Run')"
# a program started by mistake has written its line within this pause
sleep 0.3
check "              not the X11 fbrun" "$(calls '^fbrun')" 0
I key Escape
I keycode 176
check "176           Exec amixer sset Master,0 1+" "$(wait_for 1 calls '^amixer sset Master,0 1+$')" 1
I keycode 174
check "174           Exec amixer sset Master,0 1-" "$(wait_for 1 calls '^amixer sset Master,0 1-$')" 1
I keycode 160
check "160           Exec amixer sset Master,0 toggle" "$(wait_for 1 calls '^amixer sset Master,0 toggle$')" 1

# --- killing and closing -------------------------------------------------------------------------------
open_foot victim
n=$(count); I key Mod1+F5
check "Mod1 F5       Kill" "$(wait_for $(( n - 1 )) count)" $(( n - 1 ))
open_foot victim2
n=$(count); I key Mod1+F4
check "Mod1 F4       Close" "$(wait_for $(( n - 1 )) count)" $(( n - 1 ))

I key Control+Mod1+Delete
check "Control Mod1 Delete Exit" "$(wait_for ended $H running)" ended
grep -E "Assertion|Aborted|AddressSanitizer|runtime error" "$LOG" | head -3
exit $fail
