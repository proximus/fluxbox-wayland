#!/bin/sh
# dialog.sh - the text input dialogs: Exec fbrun (Mod1 F2) opens the run
# dialog, which runs the command line, completes programs with Tab, keeps a
# history (fbrun_history) and edits like a shell (also with key repeat);
# CommandDialog runs fluxbox commands (Tab completes them); SetTitleDialog,
# SetWorkspaceNameDialog and SetResourceValueDialog change and save; Escape
# and a click outside close a dialog without doing anything.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
# a virtual keyboard with dead keys at levels it can reach (us intl:
# ` and ~ on the grave key, ' the acute)
Iintl() { . /tmp/fbwl-headless.env; XKB_DEFAULT_LAYOUT=us XKB_DEFAULT_VARIANT=intl WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
dlg() { $H remote _dialog | tr '\t' '\n' | sed -n "s/^$1=//p"; }
state() { $H remote _dialog | cut -f1; }
CFG=/tmp/fbwl-dialogtest
rm -rf $CFG; mkdir -p $CFG/bin
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.keyFile: %s/keys\n' $CFG $CFG > $CFG/init
printf 'Mod1 F2 :Exec fbrun\n' > $CFG/keys
# a program for the run dialog: it records how it was called
printf '#!/bin/sh\necho "$*" >> %s/ran\n' $CFG > $CFG/bin/fbwltestprog
chmod +x $CFG/bin/fbwltestprog
tb_visible() { $H remote _toolbar | cut -f1; }
PATH=$CFG/bin:$PATH FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
wait_for visible=1 tb_visible >/dev/null
. /tmp/fbwl-headless.env
# the dialog's keys are handled when fbwl-input returns; what a program
# started from it, a client or a reload does is waited for
state_title() { echo "$(state) $(dlg title)"; }
ran() { cat $CFG/ran 2>/dev/null; }

# --- the run dialog
check "no dialog at first" "$(state)" closed
I key Mod1+F2
check "Mod1 F2 (Exec fbrun): the run dialog" "$(wait_for "open Run" state_title)" "open Run"
check "the run dialog's prompt" "$(dlg prompt)" '$ '
check "and its hint while the line is empty" "$(dlg hint)" "program or command line, Tab completes"
# dragging its title moves it (like fluxbox' TextDialog); it stays open
x0=$(dlg x); y0=$(dlg y)
moved() { echo "$(state) $(( $(dlg x) - x0 )),$(( $(dlg y) - y0 ))"; }
I drag $((x0 + 40)) $((y0 + 6)) $((x0 + 240)) $((y0 + 106))
check "dragging the title moves it" "$(wait_for "open 200,100" moved)" "open 200,100"
I type fbwltes key Tab
check "Tab completes the program" "$(wait_for "fbwltestprog " dlg text)" "fbwltestprog "
check "the hint is gone once there is text" "$(dlg hint)" ""
I type hello key Return
check "Enter runs it" "$(wait_for hello ran)" hello
check "and closes the dialog" "$(state)" closed
check "the history file" "$(cat $CFG/fbrun_history)" "fbwltestprog hello"
I key Mod1+F2 key Up
check "Up: the last command again" "$(wait_for "fbwltestprog hello" dlg text)" "fbwltestprog hello"
I key Escape
check "Escape closes" "$(wait_for closed state)" closed
# a program started by mistake has written its line within this pause
sleep 0.3
check "without running anything" "$(wc -l < $CFG/ran | tr -d ' ')" 1

# editing like in a shell
$H remote RunDialog >/dev/null
wait_for open state >/dev/null
# a key typed and let go does not repeat: watched for longer than the
# repeat delay (600 ms)
I type xyz; sleep 1.5
check "a released key does not repeat" "$(dlg text)" xyz
I key Control+u
# dead keys, as typed with a Swedish keyboard's ~ (AltGr+¨, Space)
Iintl key dead_tilde key space key dead_acute key e
check "dead keys: ~ and é" "$(wait_for "~é" dlg text)" "~é"
check "and the dead key alone types nothing" "$(Iintl key dead_tilde; dlg text)" "~é"
Iintl key space key Control+u
text_cursor() { echo "$(dlg text) $(dlg cursor)"; }
I type abcd key Left key Left key BackSpace
check "Left, Backspace" "$(wait_for "acd 1" text_cursor)" "acd 1"
I key Control+e type x key Control+a key Delete
check "Ctrl+E, Ctrl+A, Delete" "$(wait_for "cdx 0" text_cursor)" "cdx 0"
I key Control+k
check "Ctrl+K" "$(wait_for "" dlg text)" ""
I type "one two three" key Control+w
check "Ctrl+W: the word before the cursor" "$(wait_for "one two " dlg text)" "one two "
# a held key repeats (the dialog has the keyboard, not a client)
I type aaaaaaaaaaaaaaaaaaaa
before=$(dlg text | wc -c)
I keydown BackSpace wait 1500 keyup BackSpace
after=$(dlg text | wc -c)
check "a held Backspace repeats" "$([ $((before - after)) -gt 5 ] && echo yes || echo "no ($before -> $after)")" yes
# a click outside closes it
I move 5 5 click 1
check "a click outside closes it" "$(wait_for closed state)" closed

# --- CommandDialog: fluxbox commands, Tab completes the name
current_ws() { $H remote _workspace | head -1 | tr '\t' '\n' | sed -n 's/^current=//p'; }
$H remote CommandDialog >/dev/null
check "CommandDialog" "$(wait_for Command dlg title)" Command
check "CommandDialog's prompt and hint" "$(dlg prompt)|$(dlg hint)" ": |fluxbox command, e.g. Workspace 2 (Tab completes)"
I type workspacem key Tab
check "Tab completes the command" "$(wait_for "workspacemenu " dlg text)" "workspacemenu "
I key Control+u type "Workspace 3" key Return
check "Workspace 3 runs" "$(wait_for 3 current_ws)" 3

# --- SetWorkspaceNameDialog: the current workspace, saved in init
ws_name() { $H remote _workspace | sed -n 4p | cut -f2; }
saved_name() { grep -c 'workspaceNames:.*Mail' $CFG/init; }
NAME=$(ws_name)
$H remote SetWorkspaceNameDialog >/dev/null
check "SetWorkspaceNameDialog starts with the name" "$(wait_for "$NAME" dlg text)" "$NAME"
I key Control+u type Mail key Return
check "the workspace is called Mail" "$(wait_for Mail ws_name)" Mail
check "saved in init" "$(wait_for 1 saved_name)" 1

# --- SetTitleDialog on a window
titled() { $H remote _windows | grep -c "title=$1"; }
csd_focused() { $H remote _windows | grep -c 'focused=1.*title=csd'; }
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 60 0 & C=$!
wait_for 1 csd_focused >/dev/null
$H remote SetTitleDialog >/dev/null
check "SetTitleDialog starts with the title" "$(wait_for csd dlg text)" csd
I key Control+u type renamed key Return
check "the window has the new title" "$(wait_for 1 titled renamed)" 1
$H remote SetTitleDialog >/dev/null
wait_for renamed dlg text >/dev/null
I key Control+u key Return
check "empty: its own title again" "$(wait_for 1 titled csd)" 1
kill $C 2>/dev/null; wait $C 2>/dev/null

# --- SetResourceValueDialog: name value, saved and applied
saved_visible() { grep -c '^session.screen0.toolbar.visible:[[:space:]]*false' $CFG/init; }
$H remote SetResourceValueDialog >/dev/null
wait_for open state >/dev/null
I type session key period type screen0 key period type toolbar key period type "visible false" key Return
check "SetResourceValueDialog applies it" "$(wait_for visible=0 tb_visible)" "visible=0"
check "and saves it in init" "$(wait_for 1 saved_visible)" 1

running() { pgrep -f 'build[^ ]*/fluxbox-wayland -d' >/dev/null && echo running || echo exited; }
$H stop >/dev/null 2>&1; wait_for exited running >/dev/null
check "no crash" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer|runtime error' /tmp/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all dialog tests passed"
exit $fail
