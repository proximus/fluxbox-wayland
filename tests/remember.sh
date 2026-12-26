#!/bin/sh
# remember.sh - the window menu's Remember... (#34, fluxbox' Remember menu):
# its entries remember a window's attributes in the apps file (a new entry
# (name=...) (class=...)), ticked when remembered, chosen again forgotten;
# Forget removes the entry; Save on close ([Close] {yes}) saves the values
# when the window closes. The apps file is changed line by line: comments,
# groups and other entries stay. [Tab] {no}, [FocusNewWindow] {no}.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
wfield() { $H remote _windows | awk -F'\t' -v t="title=$1" -v f="$2" '{ok=0; v=""; for (i=1;i<=NF;i++) { if ($i==t) ok=1; if (index($i,f"=")==1) v=substr($i,length(f)+2) } if (ok) print v}'; }
focused() { $H remote _windows | awk -F'\t' '$3=="focused=1" { for (i=1;i<=NF;i++) if (index($i,"title=")==1) print substr($i,7) }'; }
item() { I move $($H remote "_menuitem $1") click 1; sleep 0.5; }
CFG=/tmp/fbwl-remembertest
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
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5
. /tmp/fbwl-headless.env
client() { WAYLAND_DISPLAY=$WAYLAND_DISPLAY CSD_APPID=$1 CSD_TITLE=$2 ./$B/tests/csd-client 120 0 & }

client keeper keeper; K=$!; sleep 0.6
$H remote "MoveTo 100 80" >/dev/null; $H remote "ResizeTo 400 300" >/dev/null; sleep 0.4
G0=$(wfield keeper geom)
$H remote WindowMenu >/dev/null; sleep 0.4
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
I key Escape; sleep 0.3

# the entry applies to the next start: the same place
kill $K; wait $K 2>/dev/null; sleep 0.4
client keeper keeper; K=$!; sleep 0.8
check "started again: the remembered place" "$(wfield keeper geom | cut -d, -f1,2)" "$(echo "$G0" | cut -d, -f1,2)"

# Save on close: moved and closed, the entry has the new place
$H remote WindowMenu >/dev/null; sleep 0.4
item Remember...
item "Save on close"
I key Escape; sleep 0.3
check "Save on close: [Close] {yes}" "$(grep -c '^  \[Close\]	{yes}$' $CFG/apps)" 1
$H remote "MoveTo 300 200" >/dev/null; sleep 0.4
G1=$(wfield keeper geom)
kill $K; wait $K 2>/dev/null; sleep 0.5
client keeper keeper; K=$!; sleep 0.8
check "closed and started again: where it was closed" "$(wfield keeper geom | cut -d, -f1,2)" "$(echo "$G1" | cut -d, -f1,2)"

# Forget: the entry gone, the file as it was
$H remote WindowMenu >/dev/null; sleep 0.4
item Remember...
item Forget
I key Escape; sleep 0.3
check "Forget: the file as before" "$(cmp -s $CFG/apps $CFG/apps.orig && echo same)" same
kill $K; wait $K 2>/dev/null

# [Tab] {no}: Attach does not tab it (two others it does)
client plain1 plain1; P1=$!; sleep 0.6
client plain2 plain2; P2=$!; sleep 0.6
$H remote "Attach (title=plain.)" >/dev/null; sleep 0.5
check "Attach: two ordinary windows in one" "$($H remote _windows | grep -c 'tabs=2')" 1
kill $P1 $P2 2>/dev/null; wait $P1 $P2 2>/dev/null; sleep 0.3
client notab notab; N1=$!; sleep 0.6
client other other; N2=$!; sleep 0.6
$H remote "Attach (title=notab|other)" >/dev/null; sleep 0.5
check "[Tab] {no}: not tabbed" "$(wfield notab tabs) $(wfield other tabs)" "1 1"
# [FocusNewWindow] {no}: a new one does not take the focus
client nofocus nofocus; N3=$!; sleep 0.6
check "[FocusNewWindow] {no}: the focus stays" "$(focused)" other
kill $N1 $N2 $N3 2>/dev/null; wait 2>/dev/null

$H stop >/dev/null 2>&1
[ $fail = 0 ] && echo "all remember tests passed"
exit $fail
