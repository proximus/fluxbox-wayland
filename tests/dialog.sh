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
PATH=$CFG/bin:$PATH FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5
. /tmp/fbwl-headless.env

# --- the run dialog
check "no dialog at first" "$(state)" closed
I key Mod1+F2; sleep 0.4
check "Mod1 F2 (Exec fbrun): the run dialog" "$(state) $(dlg title)" "open Run"
check "the run dialog's prompt" "$(dlg prompt)" '$ '
check "and its hint while the line is empty" "$(dlg hint)" "program or command line, Tab completes"
# dragging its title moves it (like fluxbox' TextDialog); it stays open
x0=$(dlg x); y0=$(dlg y)
I drag $((x0 + 40)) $((y0 + 6)) $((x0 + 240)) $((y0 + 106)); sleep 0.3
check "dragging the title moves it" "$(state) $(( $(dlg x) - x0 )),$(( $(dlg y) - y0 ))" "open 200,100"
I type fbwltes key Tab; sleep 0.2
check "Tab completes the program" "$(dlg text)" "fbwltestprog "
check "the hint is gone once there is text" "$(dlg hint)" ""
I type hello key Return; sleep 0.6
check "Enter runs it" "$(cat $CFG/ran 2>/dev/null)" hello
check "and closes the dialog" "$(state)" closed
check "the history file" "$(cat $CFG/fbrun_history)" "fbwltestprog hello"
I key Mod1+F2 key Up; sleep 0.3
check "Up: the last command again" "$(dlg text)" "fbwltestprog hello"
I key Escape; sleep 0.3
check "Escape closes" "$(state)" closed
check "without running anything" "$(wc -l < $CFG/ran | tr -d ' ')" 1

# editing like in a shell
$H remote RunDialog >/dev/null; sleep 0.3
# a key typed and let go does not repeat (longer than the repeat delay)
I type xyz; sleep 1.5
check "a released key does not repeat" "$(dlg text)" xyz
I key Control+u; sleep 0.2
# dead keys, as typed with a Swedish keyboard's ~ (AltGr+¨, Space)
Iintl key dead_tilde key space key dead_acute key e; sleep 0.3
check "dead keys: ~ and é" "$(dlg text)" "~é"
check "and the dead key alone types nothing" "$(Iintl key dead_tilde; sleep 0.2; dlg text)" "~é"
Iintl key space key Control+u; sleep 0.2
I type abcd key Left key Left key BackSpace; sleep 0.2
check "Left, Backspace" "$(dlg text) $(dlg cursor)" "acd 1"
I key Control+e type x key Control+a key Delete; sleep 0.2
check "Ctrl+E, Ctrl+A, Delete" "$(dlg text) $(dlg cursor)" "cdx 0"
I key Control+k; sleep 0.2
check "Ctrl+K" "$(dlg text)" ""
I type "one two three" key Control+w; sleep 0.2
check "Ctrl+W: the word before the cursor" "$(dlg text)" "one two "
# a held key repeats (the dialog has the keyboard, not a client)
I type aaaaaaaaaaaaaaaaaaaa; sleep 0.2
before=$(dlg text | wc -c)
I keydown BackSpace wait 1500 keyup BackSpace; sleep 0.2
after=$(dlg text | wc -c)
check "a held Backspace repeats" "$([ $((before - after)) -gt 5 ] && echo yes || echo "no ($before -> $after)")" yes
# a click outside closes it
I move 5 5 click 1; sleep 0.3
check "a click outside closes it" "$(state)" closed

# --- CommandDialog: fluxbox commands, Tab completes the name
$H remote CommandDialog >/dev/null; sleep 0.3
check "CommandDialog" "$(dlg title)" Command
check "CommandDialog's prompt and hint" "$(dlg prompt)|$(dlg hint)" ": |fluxbox command, e.g. Workspace 2 (Tab completes)"
I type workspacem key Tab; sleep 0.2
check "Tab completes the command" "$(dlg text)" "workspacemenu "
I key Control+u type "Workspace 3" key Return; sleep 0.4
check "Workspace 3 runs" "$($H remote _workspace | head -1 | tr '\t' '\n' | sed -n 's/^current=//p')" 3

# --- SetWorkspaceNameDialog: the current workspace, saved in init
$H remote SetWorkspaceNameDialog >/dev/null; sleep 0.3
check "SetWorkspaceNameDialog starts with the name" "$(dlg text)" "$($H remote _workspace | sed -n 4p | cut -f2)"
I key Control+u type Mail key Return; sleep 0.4
check "the workspace is called Mail" "$($H remote _workspace | sed -n 4p | cut -f2)" Mail
check "saved in init" "$(grep -c 'workspaceNames:.*Mail' $CFG/init)" 1

# --- SetTitleDialog on a window
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 60 0 & C=$!
sleep 0.8
$H remote SetTitleDialog >/dev/null; sleep 0.3
check "SetTitleDialog starts with the title" "$(dlg text)" csd
I key Control+u type renamed key Return; sleep 0.4
check "the window has the new title" "$($H remote _windows | grep -c 'title=renamed')" 1
$H remote SetTitleDialog >/dev/null; sleep 0.3
I key Control+u key Return; sleep 0.4
check "empty: its own title again" "$($H remote _windows | grep -c 'title=csd')" 1
kill $C 2>/dev/null; wait $C 2>/dev/null

# --- SetResourceValueDialog: name value, saved and applied
$H remote SetResourceValueDialog >/dev/null; sleep 0.3
I type session key period type screen0 key period type toolbar key period type "visible false" key Return; sleep 1
check "SetResourceValueDialog applies it" "$($H remote _toolbar | cut -f1)" "visible=0"
check "and saves it in init" "$(grep -c '^session.screen0.toolbar.visible:[[:space:]]*false' $CFG/init)" 1

$H stop >/dev/null 2>&1
check "no crash" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer|runtime error' /tmp/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all dialog tests passed"
exit $fail
