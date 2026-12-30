#!/bin/sh
# contenttype.sh - what a window says it shows (content-type-v1, #45): none,
# photo, video or game, in _windows (content=) and in client patterns
# ((contenttype=game)); the apps file's [ContentType] says it for a
# window whose program does not (X11 programs, Steam's games). With
# session.screen0.output.<name>.adaptiveSync
# auto a fullscreen game gets its own rate and any other (a video too:
# its 24, 30 or 60 fps fit into the highest rate, and an OLED flickers at a
# low one)
# fullscreen window is held steady like the desktop (fullscreen: any).
# FBWL_TEST_OUTPUT_VRR=1: the headless monitor counts as one that can.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
of() { $H remote _outputs | awk -F'\t' -v f="$1" '{ for (i=3;i<=NF;i++) if (index($i,f"=")==1) print substr($i,length(f)+2) }' | head -1; }
# adaptive sync on, held steady
plan() { echo "$(of vrrwant) $(of vrrsteady)"; }
wfield() { $H remote _windows | awk -F'\t' -v t="title=$1" -v f="$2" '{ok=0; v=""; for (i=1;i<=NF;i++) { if ($i==t) ok=1; if (index($i,f"=")==1) v=substr($i,length(f)+2) } if (ok) print v}'; }
CFG=$FBWL_RUN/fbwl-contenttypetest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n  [config] (Configuration)\n[end]\n' > $CFG/menu
# a window whose program says nothing: a game by the apps file
printf '[app] (title=ruled)\n  [ContentType]\t{game}\n[end]\n[app] (title=wrong)\n  [ContentType]\t{sometimes}\n[end]\n' > $CFG/apps
printf 'session.menuFile: %s/menu\nsession.appsFile: %s/apps\n' $CFG $CFG > $CFG/init
printf 'session.screen0.output.HEADLESS-1.adaptiveSync:\tauto\n' > $CFG/init-wayland
FBWL_TEST_OUTPUT_VRR=1 FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1
. $FBWL_RUN/fbwl-headless.env
window() { CSD_TITLE=$1 CSD_CONTENT=$2 WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 60 0 & }

window game game; G=$!
wait_for game focused_title >/dev/null
window page none; N=$!
wait_for page focused_title >/dev/null
window film video; V=$!
wait_for film focused_title >/dev/null
check "a game says so" "$(wfield game content)" game
check "a video" "$(wfield film content)" video
check "a window that says none" "$(wfield page content)" none
check "a pattern for it: (contenttype=game)" "$($H remote "NextWindow (contenttype=game)" >/dev/null; focused_title)" game
check "and (contenttype=none)" "$($H remote "NextWindow (contenttype=none)" >/dev/null; focused_title)" page
# the apps file: [ContentType] {game} for a program that says nothing
CSD_TITLE=ruled WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 60 0 & R=$!
wait_for ruled focused_title >/dev/null
check "[ContentType] {game}: a game" "$(wfield ruled content)" game
CSD_TITLE=wrong WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 60 0 & X=$!
wait_for wrong focused_title >/dev/null
check "a value that is none: what the program says" "$(wfield wrong content)" none
check "and said" "$(grep -c 'apps: \[ContentType\] {sometimes}: none, photo, video or game' $FBWL_RUN/fbwl-headless.log)" 1
kill $X 2>/dev/null; wait $X 2>/dev/null

# auto: the desktop held steady; a fullscreen window that is no game too
check "auto, the desktop: on, steady" "$(wait_for "1 1" plan)" "1 1"
$H remote "NextWindow (title=page)" >/dev/null
$H remote Fullscreen >/dev/null; drawn
check "auto, a fullscreen window that is no game: still steady" "$(plan)" "1 1"
$H remote Fullscreen >/dev/null; drawn
$H remote "NextWindow (contenttype=game)" >/dev/null
$H remote Fullscreen >/dev/null; drawn
check "auto, a fullscreen game: its own rate" "$(plan)" "1 0"
$H remote Fullscreen >/dev/null; drawn
check "back to the desktop: steady" "$(plan)" "1 1"
$H remote "NextWindow (title=ruled)" >/dev/null
$H remote Fullscreen >/dev/null; drawn
check "auto, a fullscreen game by the apps file: its own rate" "$(plan)" "1 0"
$H remote Fullscreen >/dev/null; drawn
$H remote "NextWindow (contenttype=video)" >/dev/null
$H remote Fullscreen >/dev/null; drawn
check "auto, a fullscreen video: steady too (no flicker at a low rate)" "$(plan)" "1 1"
$H remote Fullscreen >/dev/null; drawn

# fullscreen (the default): any fullscreen window
printf 'session.screen0.output.HEADLESS-1.adaptiveSync:\tfullscreen\n' > $CFG/init-wayland
reconfigure
$H remote "NextWindow (contenttype=none)" >/dev/null
$H remote Fullscreen >/dev/null; drawn
check "fullscreen: a fullscreen window that is no game gets its own rate too" "$(plan)" "1 0"
$H remote Fullscreen >/dev/null; drawn

# the menu has it
check "Configuration > Display > Adaptive sync: Fullscreen games" \
    "$($H remote _menutree | grep -c '^      Fullscreen games$')" 1
kill $G $N $V $R 2>/dev/null
stopped
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer|runtime error' $FBWL_RUN/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all content type tests passed"
exit $fail
