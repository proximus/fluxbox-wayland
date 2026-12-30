#!/bin/sh
# xdgdialog.sh - dialogs of another program (portals, Flatpak): with
# xdg-foreign (v2 and v1) the dialog names its parent and is placed over it,
# on its workspace, also when it names it only after it is shown; with
# xdg-dialog-v1 it is modal: a click on the parent focuses the dialog.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
D() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY exec ./$B/tests/dialog-client "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
# a field of the window with that title
wfield() { $H remote _windows | awk -F'\t' -v t="title=$1" -v f="$2" '{ok=0; v=""; for (i=1;i<=NF;i++) { if ($i==t) ok=1; if (index($i,f"=")==1) v=substr($i,length(f)+2) } if (ok) print v}'; }
centre() { wfield "$1" geom | awk -F'[,x]' '{printf "%d,%d", $1 + $3 / 2, $2 + $4 / 2}'; }
near() { # two centres within 3 pixels
    echo "$1 $2" | awk '{split($1,a,","); split($2,b,","); dx=a[1]-b[1]; dy=a[2]-b[2]; print (dx*dx <= 9 && dy*dy <= 9) ? "yes" : "no " $1 " " $2}'
}
focused() { $H remote _windows | awk -F'\t' '$3=="focused=1" { for (i=1;i<=NF;i++) if (index($i,"title=")==1) print substr($i,7) }'; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
titled() { $H remote _windows | awk -F'\t' -v t="title=$1" '{ for (i=1;i<=NF;i++) if ($i==t) c++ } END { print c+0 }'; }
handle() { sed -n 's/^handle //p' $FBWL_RUN/fbwl-dlg-parent.out; }
has_handle() { [ -n "$(handle)" ]; }
# a parent: shown (it has the focus), exported, its handle
parent() {
    : > $FBWL_RUN/fbwl-dlg-parent.out
    D $1 120 ${2:-parent} > $FBWL_RUN/fbwl-dlg-parent.out & P=$!
    wait_until has_handle
    HANDLE=$(handle)
    wait_for ${2:-parent} focused >/dev/null
}
# a dialog: shown (placed then); gone
shown() { wait_for 1 titled "$1" >/dev/null; }
gone() { wait_for 0 titled "$1" >/dev/null; }
# gap: longer than session.doubleClickInterval (250 ms) after a click of
# the same button, so the next press is not taken for a double click
gap() { sleep 0.3; }
CFG=$FBWL_RUN/fbwl-xdgdialogtest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.keyFile: %s/keys\nsession.screen0.workspaces: 2\nsession.screen0.focusModel: ClickToFocus\n' $CFG $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true

parent export
check "the parent exported" "$([ -n "$HANDLE" ] && echo yes)" yes
$H remote "MoveTo 100 100" >/dev/null
PC=$(centre parent)

# a dialog naming the parent from the start: over it
D import "$HANDLE" 60 dialog1 & D1=$!; shown dialog1
check "a dialog of another program: centred over its parent" "$(near "$(centre dialog1)" "$PC")" yes
check "on its workspace" "$(wfield dialog1 ws)" "$(wfield parent ws)"
# not modal: a click on the parent focuses the parent
gap; I move 115 390 click 1
check "not modal: a click on the parent focuses it" "$(focused)" parent
kill $D1; wait $D1 2>/dev/null; gone dialog1

# modal: a click on the parent focuses the dialog
D import "$HANDLE" 60 modal dialog2 & D2=$!; shown dialog2
check "a modal dialog: over its parent" "$(near "$(centre dialog2)" "$PC")" yes
gap; I move 115 390 click 1
check "modal: a click on the parent focuses the dialog" "$(focused)" dialog2
kill $D2; wait $D2 2>/dev/null; gone dialog2
check "the dialog gone: the parent has the focus" "$(focused)" parent

# the parent on workspace 2, the dialog opened from workspace 1: on 2
$H remote "SendToWorkspace 2" >/dev/null
check "the parent on workspace 2" "$(wfield parent ws)" 2
D import "$HANDLE" 60 dialog3 & D3=$!; shown dialog3
check "its dialog goes to workspace 2" "$(wfield dialog3 ws)" 2
kill $D3; wait $D3 2>/dev/null; gone dialog3

# the parent named only after it is shown (when told, SIGUSR1): moved to
# it then
D import "$HANDLE" 60 late dialog4 & D4=$!; shown dialog4
check "late: first on the current workspace" "$(wfield dialog4 ws)" 1
kill -USR1 $D4
check "late: then on its parent's workspace" "$(wait_for 2 wfield dialog4 ws)" 2
check "and over it" "$(near "$(centre dialog4)" "$PC")" yes
kill $D4 $P; wait $D4 $P 2>/dev/null; gone dialog4; gone parent

# xdg-foreign v1 (GTK 3)
$H remote "Workspace 1" >/dev/null
parent export1 parent1
$H remote "MoveTo 500 200" >/dev/null
D import "$HANDLE" 60 v1 dialog5 & D5=$!; shown dialog5
check "xdg-foreign v1: over its parent" "$(near "$(centre dialog5)" "$(centre parent1)")" yes
kill $D5 $P 2>/dev/null; wait $D5 $P 2>/dev/null

stopped
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer' $FBWL_RUN/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all xdg dialog tests passed"
exit $fail
