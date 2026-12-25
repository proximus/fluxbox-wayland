#!/bin/sh
# urgency.sh - windows that want attention flash their titlebar and iconbar
# button (session.screen0.demandsAttentionTimeout) until they get the focus:
# an activation without a trusted token, a program's bell, X11's urgency
# hint; (urgent=yes) patterns match them. On another workspace: no jump
# there, its button shows on every workspace and the workspace name flashes. session.bellCommand runs on a bell. Focus protection ([FocusProtection]
# in the apps file, SetFocusProtection: Deny, Refuse, Lock, Gain) and
# noFocusWhileTypingDelay keep the focus where it is.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
A() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY exec ./$B/tests/activate-client "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
wfield() { $H remote _windows | awk -F'\t' -v t="title=$1" -v f="$2" '{ok=0; v=""; for (i=1;i<=NF;i++) { if ($i==t) ok=1; if (index($i,f"=")==1) v=substr($i,length(f)+2) } if (ok) print v}'; }
wsf() { $H remote _workspace | head -1 | tr '\t' '\n' | sed -n "s/^$1=//p"; }
focused() { $H remote _windows | awk -F'\t' '$3=="focused=1" { for (i=1;i<=NF;i++) if (index($i,"title=")==1) print substr($i,7) }'; }
# click the middle of the window with that title
clickwin() {
    g=$(wfield "$1" geom)
    x=$(echo "$g" | cut -d, -f1); y=$(echo "$g" | cut -d, -f2); w=$(echo "$g" | cut -d, -f3 | cut -dx -f1)
    I move $((x + w / 2)) $((y + 60)) click 1; sleep 0.3
}
# both looks seen within a second: it flashes
flashes() {
    seen=""
    for i in 1 2 3 4 5 6 7 8 9 10; do seen="$seen$(wfield "$1" flash)"; sleep 0.1; done
    case "$seen" in *0*1*|*1*0*) echo yes ;; *) echo "no ($seen)" ;; esac
}
CFG=/tmp/fbwl-urgencytest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
cat > $CFG/apps <<'APPS'
[app] (class=deny)
  [FocusProtection] {Deny}
[end]
[app] (class=refuse)
  [FocusProtection] {Refuse}
[end]
[app] (class=gain)
  [FocusProtection] {Gain}
[end]
APPS
printf 'session.menuFile: %s/menu\nsession.keyFile: %s/keys\nsession.appsFile: %s/apps\nsession.screen0.focusModel: ClickToFocus\nsession.screen0.demandsAttentionTimeout: 200\nsession.screen0.toolbar.tools: workspacename, iconbar, clock\nsession.screen0.iconbar.mode: {static} (workspace)\nsession.screen0.tooltipDelay: 100\n' $CFG $CFG $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5
. /tmp/fbwl-headless.env
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input wait 600000 >/dev/null 2>&1 & KB=$!
sleep 0.3

A 120 one & P1=$!; sleep 0.5; $H remote "MoveTo 20 20" >/dev/null
A 120 two & P2=$!; sleep 0.5; $H remote "MoveTo 600 350" >/dev/null; sleep 0.2
check "the newest has the focus" "$(focused)" two

# an activation without a trusted token: urgent, not focused
kill -USR1 $P1; sleep 0.4
check "activation without a trusted token: urgent, the focus stays" "$(wfield one urgent) $(focused)" "1 two"
check "it flashes (demandsAttentionTimeout 200)" "$(flashes one)" yes
check "(urgent=yes) matches it" "$($H remote "NextWindow (urgent=yes)" >/dev/null; sleep 0.3; focused)" one
check "focused: no longer urgent" "$(wfield one urgent)$(wfield one flash)" 00

# a trusted token (made from input of the focused program): the focus
clickwin two
TOKEN=$(A token)
check "a token from a focused program's input" "$([ -n "$TOKEN" ] && echo yes)" yes
sleep 0.3; clickwin two
ACTIVATE_TOKEN=$TOKEN A 120 three & P3=$!; sleep 0.5; $H remote "MoveTo 300 500" >/dev/null
clickwin two
kill -USR1 $P3; sleep 0.4
check "activation with a trusted token: the focus" "$(focused) $(wfield three urgent)" "three 0"
kill $P3; wait $P3 2>/dev/null; sleep 0.2

# a trusted token for a window on another workspace (a link opened from a
# terminal while Firefox is on another one): urgent, no jump there
clickwin two
TOKEN=$(A token)
sleep 0.3; clickwin two
ACTIVATE_TOKEN=$TOKEN A 120 far & P4=$!; sleep 0.5
$H remote "SendToWorkspace 2" >/dev/null; sleep 0.3
clickwin two
kill -USR1 $P4; sleep 0.4
check "trusted activation on another workspace: urgent, no workspace change" \
    "$(wfield far urgent) $(focused) $($H remote _workspace | head -1 | sed "s/current=\([0-9]*\).*/\1/")" "1 two 1"
# you see it: its iconbar button shows on this workspace too, the
# workspace name flashes and its tooltip says which window, where
check "its iconbar button on workspace 1 (iconbar.mode (workspace))" "$($H remote _iconbar | cut -f1 | grep -cx far)" 1
check "the workspace name: a window elsewhere wants attention" "$(wsf attention)" 1
seen=""; for i in 1 2 3 4 5 6 7 8 9 10; do seen="$seen$(wsf flash)"; sleep 0.1; done
check "the workspace name flashes" "$(case "$seen" in *0*1*|*1*0*) echo yes ;; *) echo "no ($seen)" ;; esac)" yes
TB=$($H remote _toolbar | tr '\t' '\n' | sed -n 's/^geom=//p')
TX=$(echo "$TB" | cut -d, -f1); TY=$(echo "$TB" | cut -d, -f2)
I move $((TX + 10)) $((TY + 8)); sleep 0.5
check "its tooltip: which window, on which workspace" \
    "$($H remote _tooltip | tr '\t' '\n' | sed -n 's/^text=//p')" "far ($($H remote _workspace | sed -n 's/^2\t//p'))"
# a click on its button: there
bx=$($H remote _iconbar | awk -F'\t' '$1=="far" { for (i=2;i<=NF;i++) { if (index($i,"x=")==1) x=substr($i,3); if (index($i,"w=")==1) w=substr($i,3) } print x + w / 2 }')
I move "$bx" $((TY + 8)) click 1; sleep 0.4
check "a click on its button: its workspace, focused, no more attention" \
    "$(wsf current) $(focused) $(wsf attention) $(wfield far urgent)" "2 far 0 0"
$H remote "Workspace 1" >/dev/null; sleep 0.3
check "back on workspace 1: not urgent, so no button here" "$($H remote _iconbar | cut -f1 | grep -cx far)" 0
kill $P4; wait $P4 2>/dev/null; sleep 0.2

# the bell (xdg-system-bell-v1)
clickwin two
kill -USR2 $P1; sleep 0.4
check "the bell: urgent" "$(wfield one urgent) $(focused)" "1 two"
clickwin one
check "clicked: not urgent" "$(wfield one urgent)" 0
# session.bellCommand: for every bell (also of the focused window), at most every 200 ms
printf 'session.bellCommand: sh -c "echo rung >> %s/bells"\n' $CFG > $CFG/init-wayland
$H remote Reconfigure >/dev/null; sleep 0.3
kill -USR2 $P1; sleep 0.05; kill -USR2 $P1; sleep 0.5
check "session.bellCommand: run, not twice within 200 ms" "$(cat $CFG/bells 2>/dev/null | wc -l)" 1
kill -USR2 $P1; sleep 0.5
check "and again later" "$(cat $CFG/bells 2>/dev/null | wc -l)" 2
check "the focused window's bell: no attention" "$(wfield one urgent)" 0
: > $CFG/init-wayland
$H remote Reconfigure >/dev/null; sleep 0.3

# X11: the urgency hint (xterm's bellIsUrgent)
X=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' /tmp/fbwl-headless.log | head -1)
if [ -n "$X" ] && DISPLAY=$X timeout 10 sh -c 'xdpyinfo >/dev/null 2>&1 || xwininfo -root >/dev/null 2>&1'; then
    DISPLAY=$X ./$B/tests/x11-icon 60 urgx11 >/dev/null & XP=$!
    sleep 1.5; $H remote "MoveTo 900 20" >/dev/null
    clickwin two
    kill -USR2 $XP; sleep 0.5
    check "X11 urgency hint: urgent" "$(wfield urgx11 urgent) $(focused)" "1 two"
    check "and flashes" "$(flashes urgx11)" yes
    clickwin urgx11
    check "X11: clicked, not urgent" "$(wfield urgx11 urgent)" 0
    kill $XP 2>/dev/null; wait $XP 2>/dev/null; sleep 0.3
else
    echo "skip X11 (no XWayland)"
fi

# focus protection
clickwin two
A 120 deny & PD=$!; sleep 0.6
check "[FocusProtection] {Deny}: not focused, urgent" "$(focused) $(wfield deny urgent) $(wfield deny protect)" "two 1 deny"
kill $PD; wait $PD 2>/dev/null; sleep 0.2
A 120 refuse & PR=$!; sleep 0.6
check "[FocusProtection] {Refuse}: not focused, not urgent" "$(focused) $(wfield refuse urgent)" "two 0"
kill $PR; wait $PR 2>/dev/null; sleep 0.2
$H remote "SetFocusProtection lock" >/dev/null
check "SetFocusProtection lock" "$(wfield two protect)" lock
A 120 locked & PL=$!; sleep 0.6
check "the focused window locked: a new one does not take it" "$(focused) $(wfield locked urgent)" "two 1"
kill $PL; wait $PL 2>/dev/null; sleep 0.2
$H remote "SetFocusProtection none" >/dev/null
printf 'session.screen0.focusNewWindows: false\n' >> $CFG/init
$H remote Reconfigure >/dev/null; sleep 0.3
A 120 gain & PG=$!; sleep 0.6
check "[FocusProtection] {Gain}: focused even without focusNewWindows" "$(focused)" gain
kill $PG; wait $PG 2>/dev/null; sleep 0.2
sed -i '/focusNewWindows/d' $CFG/init

# noFocusWhileTypingDelay: no new window takes the keyboard while typing
printf 'session.screen0.noFocusWhileTypingDelay: 1000\n' >> $CFG/init
$H remote Reconfigure >/dev/null; sleep 0.3
clickwin two
I key a
A 120 typing1 & PT1=$!; sleep 0.4
check "typing: a new window does not take the focus" "$(focused) $(wfield typing1 urgent)" "two 1"
sleep 1
A 120 typing2 & PT2=$!; sleep 0.5
check "a second later: it does" "$(focused)" typing2
kill $PT1 $PT2 $P1 $P2 2>/dev/null; wait $PT1 $PT2 $P1 $P2 2>/dev/null

kill $KB 2>/dev/null
$H stop >/dev/null 2>&1; sleep 0.5
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer' /tmp/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all urgency tests passed"
exit $fail
