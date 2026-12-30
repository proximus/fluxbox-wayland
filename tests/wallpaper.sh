#!/bin/sh
# wallpaper.sh - the wallpaper at startup. rootCommand "fbsetbg -r DIR" picks
# a picture in DIR, or in its subfolders when DIR has only subfolders; with
# nothing to pick the last chosen wallpaper (~/.fluxbox/lastwallpaper.wayland)
# is used instead of leaving the desktop empty.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
LOG=$FBWL_RUN/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
CFG=$FBWL_RUN/fbwl-wallpapertest
rm -rf $CFG; mkdir -p $CFG/wp/3840x1200 $CFG/pics
P=$CFG/wp/3840x1200/one.png   # a 1x1 picture
echo iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg== | base64 -d > $P
start() { FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5; }

printf 'session.screen0.rootCommand: fbsetbg -a -r %s/wp\n' $CFG > $CFG/init
printf '# written by fluxbox-wayland, fbsetbg compatible\n$full|%s||wayland\n' "$P" > $CFG/lastwallpaper.wayland
start
check "a folder with only subfolders: random among their pictures (like fbsetbg + feh)" \
      "$(grep -c "background: random from $CFG/wp\$" $LOG)" 1
check "the choice is not overwritten" "$(grep -c "$P" $CFG/lastwallpaper.wayland)" 1
$H stop

# nothing at all to pick: the last wallpaper
rm -rf $CFG/empty; mkdir -p $CFG/empty/sub
printf 'session.screen0.rootCommand: fbsetbg -a -r %s/empty\n' $CFG > $CFG/init
start
check "no pictures anywhere: nothing to pick" "$(grep -c "background: no pictures in $CFG/empty" $LOG)" 1
check "the last wallpaper is used instead" "$(grep -c "background: $P\$" $LOG)" 1
$H stop

cp "$P" $CFG/pics/
printf 'session.screen0.rootCommand: fbsetbg -a -r %s/pics\n' $CFG > $CFG/init
start
check "a folder with pictures: random pick" "$(grep -c "background: random from $CFG/pics" $LOG)" 1
check "no fallback then" "$(grep -c "background: $P\$" $LOG)" 0
$H stop

# the random pick stays while the background is drawn again (a style
# reload, a mode or scale change, the monitor coming back after a console
# switch); rootCommand runs at startup, a new session picks anew
for i in 2 3 4 5 6 7 8 9; do cp "$P" $CFG/pics/p$i.png; done
start
picks() { grep -c "background: HEADLESS-1 shows $CFG/pics/" $LOG; }
check "one pick at the start" "$(picks)" 1
for i in 1 2 3 4 5; do $H remote ReloadStyle >/dev/null; sleep 0.2; done
check "redrawing keeps the picture" "$(picks)" 1
$H remote Reconfigure >/dev/null; sleep 0.5
check "and Reconfigure too" "$(picks)" 1
$H stop
start
check "a new start: a new pick" "$(picks)" 1
$H stop
exit $fail
