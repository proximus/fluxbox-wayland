#!/bin/sh
# brightnesskeys.sh - the brightness keys out of the box (#61):
# XF86MonBrightnessUp / Down, unbound, run SetBrightness +10% / -10% for
# the monitor under the pointer over DDC/CI: ddcutil (here a fake one in
# PATH) finds its bus once (detect), then reads and sets VCP 0x10; the
# level is shown, held the key repeats; a monitor ddcutil does not know
# is said once.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
LOG=$FBWL_RUN/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
CFG=$FBWL_RUN/fbwl-brightnesstest
rm -rf $CFG; mkdir -p $CFG/bin
level() { cat $CFG/level; }
osd() { $H remote _osd | tr '\t' '\n' | sed -n "s/^$1=//p"; }
# a ddcutil with HEADLESS-1 on bus 3, brightness out of 200
cat > $CFG/bin/ddcutil <<FAKE
#!/bin/sh
echo "\$*" >> $CFG/calls
case "\$*" in
"detect --terse") printf 'Display 1\n   I2C bus:          /dev/i2c-3\n   DRM connector:    card0-HEADLESS-1\n' ;;
"--bus 3 getvcp 10 --terse") echo "VCP 10 C \$(cat $CFG/level) 200" ;;
"--bus 3 --noverify setvcp 10 "*) echo "\$6" > $CFG/level ;;
*) exit 1 ;;
esac
FAKE
chmod +x $CFG/bin/ddcutil
echo 100 > $CFG/level
printf 'Mod1 F2 :Exec true\n' > $CFG/keys
printf 'session.keyFile: %s/keys\n' $CFG > $CFG/init
tb_visible() { $H remote _toolbar | cut -f1; }
calls() { grep -c "$1" $CFG/calls; }
osd_line() { echo "$(osd shown) $(osd label) $(osd level)"; }
repeated() { n=$(level); [ "$n" -ge 60 ] && echo repeats || echo "level $n"; }
PATH=$CFG/bin:$PATH FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1
wait_for visible=1 tb_visible >/dev/null

# what ddcutil is asked comes before the level it sets: once the level is
# there, a read or a detect for it is in the calls
I move 100 100 \; key XF86MonBrightnessUp
check "the monitor found once (detect)" "$(wait_for 1 calls '^detect --terse')" 1
check "brightness up: 50% -> 60% (of 200)" "$(wait_for 120 level)" 120
check "the level on screen" "$(wait_for "1 Brightness 60% 60" osd_line)" "1 Brightness 60% 60"
I key XF86MonBrightnessDown
check "brightness down" "$(wait_for 100 level)" 100
check "read once while it is fresh" "$(calls 'getvcp')" 1
I key XF86MonBrightnessDown
wait_for 80 level >/dev/null
check "still one detect" "$(calls '^detect --terse')" 1
# the level read is old after 5 s: then read again (the time is what this
# checks)
echo 190 > $CFG/level; sleep 5.2
I key XF86MonBrightnessUp
check "an old level is read again: 95% -> 100%" "$(wait_for 200 level)" 200
echo 20 > $CFG/level; sleep 5.2
I keydown XF86MonBrightnessUp \; wait 1600 \; keyup XF86MonBrightnessUp
check "held, it repeats" "$(wait_for repeats repeated)" repeats
$H stop

# a monitor ddcutil does not know
said() { grep -c 'brightness: HEADLESS-1 has no DDC/CI' $LOG; }
sed -i 's/card0-HEADLESS-1/card0-DP-9/' $CFG/bin/ddcutil
PATH=$CFG/bin:$PATH FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1
wait_for visible=1 tb_visible >/dev/null
I move 100 100 \; key XF86MonBrightnessUp
wait_for 1 said >/dev/null
# a second key: saying it again would be a second detect and line; within
# this pause it would be there
I key XF86MonBrightnessUp; sleep 0.5
check "no DDC/CI for it: said once" "$(said)" 1
$H stop
exit $fail
