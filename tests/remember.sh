#!/bin/sh
# remember.sh - the window menu's Remember... (#34, fluxbox' Remember menu):
# its entries remember a window's attributes in the apps file (a new entry
# (name=...) (class=...)), ticked when remembered, chosen again forgotten;
# Forget removes the entry; Save on close ([Close] {yes}) saves the values
# when the window closes. The apps file is changed line by line: comments,
# groups and other entries stay; the last item of an entry unticked, the
# entry goes. The file edited by hand is read again before it is used (no
# Reconfigure). [Tab] {no}, [FocusNewWindow] {no}.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
wfield() { $H remote _windows | awk -F'\t' -v t="title=$1" -v f="$2" '{ok=0; v=""; for (i=1;i<=NF;i++) { if ($i==t) ok=1; if (index($i,f"=")==1) v=substr($i,length(f)+2) } if (ok) print v}'; }
focused() { $H remote _windows | awk -F'\t' '$3=="focused=1" { for (i=1;i<=NF;i++) if (index($i,"title=")==1) print substr($i,7) }'; }
. tests/lib/wait.sh
# gap: longer than session.doubleClickInterval (250 ms) after a click of
# the same button, so the next press is not taken for a double click
gap() { sleep 0.3; }
# a click on the open menu's item: done when the click is (fbwl-input waits
# for the compositor), the apps file is written then
item() { gap; I move $($H remote "_menuitem $1") click 1; }
menu() { $H remote _menu; }
apps_like() { $H remote _windows | grep -c "app=$1"; }
titled() { $H remote _windows | awk -F'\t' -v t="title=$1" '{ for (i=1;i<=NF;i++) if ($i==t) c++ } END { print c+0 }'; }
# started: it has the focus (or with [FocusNewWindow] {no}: it is there),
# drawn at the size it was sent
started() {
    if [ "${2:-}" = nofocus ]; then wait_for 1 titled "$1" >/dev/null; else wait_for "$1" focused >/dev/null; fi
    wait_for 0 wfield "$1" configuring >/dev/null
}
CFG=$FBWL_RUN/fbwl-remembertest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf '[begin]\n  [shade]\n  [extramenus]\n  [close]\n[end]\n' > $CFG/windowmenu
cat > $CFG/apps <<'APPS'
# my apps
[app] (name=mpv) (class=mpv)
  [Layer]	{2}
[end]

[group] (workspace)
[app] (name=one)
[app] (name=two)
  [Sticky]	{yes}
[end]
[app] (class=notab)
  [Tab]	{no}
[end]
[app] (class=nofocus)
  [FocusNewWindow]	{no}
[end]
APPS
cp $CFG/apps $CFG/apps.orig
printf 'session.menuFile: %s/menu\nsession.keyFile: %s/keys\nsession.appsFile: %s/apps\nsession.screen0.windowMenu: %s/windowmenu\nsession.screen0.focusModel: ClickFocus\n' $CFG $CFG $CFG $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
. $FBWL_RUN/fbwl-headless.env
client() { WAYLAND_DISPLAY=$WAYLAND_DISPLAY CSD_APPID=$1 CSD_TITLE=$2 ./$B/tests/csd-client 120 0 & }

client keeper keeper; K=$!; started keeper
$H remote "MoveTo 100 80" >/dev/null; $H remote "ResizeTo 400 300" >/dev/null
wait_for 0 wfield keeper configuring >/dev/null
G0=$(wfield keeper geom)
$H remote WindowMenu >/dev/null; wait_for open menu >/dev/null
check "the window menu has Remember..." "$($H remote '_menuitem Remember...' | grep -c none)" 0
item Remember...
check "nothing remembered: no entry yet" "$(grep -c keeper $CFG/apps)" 0
item Position
item Dimensions
check "Position and Dimensions: a new entry" "$(grep -c '^\[app\] (name=keeper) (class=keeper)$' $CFG/apps)" 1
check "with the window's place" "$(grep -c '^  \[Position\]	(UPPERLEFT)	{' $CFG/apps)" 1
check "and its size (the window's own)" "$(sed -n 's/^  \[Dimensions\]	{\(.*\)}$/\1/p' $CFG/apps)" "$(wfield keeper client | tr x ' ')"
check "the rest of the file byte for byte" "$(head -16 $CFG/apps | cmp -s - $CFG/apps.orig && echo same)" same
item Position
check "Position again: forgotten" "$(grep -c 'Position' $CFG/apps)" 0
item Position
I key Escape; wait_for closed menu >/dev/null

# the entry applies to the next start: the same place
kill $K; wait $K 2>/dev/null; wait_for 0 titled keeper >/dev/null
client keeper keeper; K=$!; started keeper
check "started again: the remembered place" "$(wfield keeper geom | cut -d, -f1,2)" "$(echo "$G0" | cut -d, -f1,2)"

# Save on close: moved and closed, the entry has the new place
$H remote WindowMenu >/dev/null; wait_for open menu >/dev/null
item Remember...
item "Save on close"
I key Escape; wait_for closed menu >/dev/null
check "Save on close: [Close] {yes}" "$(grep -c '^  \[Close\]	{yes}$' $CFG/apps)" 1
$H remote "MoveTo 300 200" >/dev/null
G1=$(wfield keeper geom)
# saved when the window is gone
kill $K; wait $K 2>/dev/null; wait_for 0 titled keeper >/dev/null
client keeper keeper; K=$!; started keeper
check "closed and started again: where it was closed" "$(wfield keeper geom | cut -d, -f1,2)" "$(echo "$G1" | cut -d, -f1,2)"

# Forget: the entry gone, the file as it was
$H remote WindowMenu >/dev/null; wait_for open menu >/dev/null
item Remember...
item Forget
I key Escape; wait_for closed menu >/dev/null
check "Forget: the file as before" "$(cmp -s $CFG/apps $CFG/apps.orig && echo same)" same

# [Tab] {no}: Attach does not tab it (two others it does)
kill $K; wait $K 2>/dev/null; wait_for 0 titled keeper >/dev/null
client plain1 plain1; P1=$!; started plain1
client plain2 plain2; P2=$!; started plain2
# Attach is done when the remote command returns
$H remote "Attach (title=plain.)" >/dev/null
check "Attach: two ordinary windows in one" "$($H remote _windows | grep -c 'tabs=2')" 1
kill $P1 $P2 2>/dev/null; wait $P1 $P2 2>/dev/null
wait_for 0 apps_like plain >/dev/null
client notab notab; N1=$!; started notab
client other other; N2=$!; started other
$H remote "Attach (title=notab|other)" >/dev/null
check "[Tab] {no}: not tabbed" "$(wfield notab tabs) $(wfield other tabs)" "1 1"
# [FocusNewWindow] {no}: a new one does not take the focus (decided when
# it is shown)
client nofocus nofocus; N3=$!; started nofocus nofocus
check "[FocusNewWindow] {no}: the focus stays" "$(focused)" other
kill $N1 $N2 $N3 2>/dev/null; wait 2>/dev/null

# the apps file edited by hand while it runs: read again before a new
# window is matched, no Reconfigure (as fluxbox does)
{ printf '[app] (class=handmade)\n  [Sticky]\t{yes}\n[end]\n'; cat $CFG/apps; } > $CFG/apps.new && mv $CFG/apps.new $CFG/apps
client handmade handmade; HM=$!; started handmade
check "a rule added by hand: used at once" "$(wfield handmade ws)" -1
check "the log says it was read again" "$(grep -c 'apps: .* changed: read again' $FBWL_RUN/fbwl-headless.log)" 1
# edited again (a rule before it): Remember changes handmade's own rule,
# found in the file as it is now; its last item unticked, the rule goes
# (an empty one would still be the first that matches)
{ printf '[app] (class=spare)\n  [Layer]\t{4}\n[end]\n'; cat $CFG/apps; } > $CFG/apps.new && mv $CFG/apps.new $CFG/apps
$H remote "NextWindow (title=handmade)" >/dev/null; wait_for handmade focused >/dev/null
$H remote WindowMenu >/dev/null; wait_for open menu >/dev/null
item Remember...
item Sticky
I key Escape; wait_for closed menu >/dev/null
check "Sticky unticked, the last: the rule gone" "$(grep -c handmade $CFG/apps)" 0
check "the rule before it kept" "$(grep -A1 '(class=spare)' $CFG/apps | grep -c 'Layer')" 1
check "the rest of the file as before" "$(tail -n +4 $CFG/apps | cmp -s - $CFG/apps.orig && echo same)" same
kill $HM 2>/dev/null; wait $HM 2>/dev/null

$H stop >/dev/null 2>&1
[ $fail = 0 ] && echo "all remember tests passed"
exit $fail
