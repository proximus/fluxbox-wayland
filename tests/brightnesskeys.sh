#!/bin/sh
# brightnesskeys.sh - the brightness keys out of the box (#61):
# XF86MonBrightnessUp / Down, unbound, run SetBrightness +10% / -10% for
# the monitor under the pointer over DDC/CI: ddcutil (here a fake one in
# PATH) finds its bus once (detect), then reads and sets VCP 0x10; the
# level is shown, held the key repeats; a monitor ddcutil does not know
# is said once.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
LOG=/tmp/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
CFG=/tmp/fbwl-brightnesstest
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
PATH=$CFG/bin:$PATH FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1; sleep 0.5

I move 100 100 \; key XF86MonBrightnessUp; sleep 0.8
check "the monitor found once (detect)" "$(grep -c '^detect --terse' $CFG/calls)" 1
check "brightness up: 50% -> 60% (of 200)" "$(level)" 120
check "the level on screen" "$(osd shown) $(osd label) $(osd level)" "1 Brightness 60% 60"
I key XF86MonBrightnessDown; sleep 0.8
check "brightness down" "$(level)" 100
check "read once while it is fresh" "$(grep -c 'getvcp' $CFG/calls)" 1
I key XF86MonBrightnessDown; sleep 0.8
check "still one detect" "$(grep -c '^detect --terse' $CFG/calls)" 1
echo 190 > $CFG/level; sleep 5.2
I key XF86MonBrightnessUp; sleep 0.8
check "an old level is read again: 95% -> 100%" "$(level)" 200
echo 20 > $CFG/level; sleep 5.2
I keydown XF86MonBrightnessUp \; wait 1600 \; keyup XF86MonBrightnessUp; sleep 1
check "held, it repeats" "$(n=$(level); [ "$n" -ge 60 ] && echo repeats || echo "level $n")" repeats
$H stop

# a monitor ddcutil does not know
sed -i 's/card0-HEADLESS-1/card0-DP-9/' $CFG/bin/ddcutil
PATH=$CFG/bin:$PATH FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1; sleep 0.5
I move 100 100 \; key XF86MonBrightnessUp; sleep 0.8; I key XF86MonBrightnessUp; sleep 0.5
check "no DDC/CI for it: said once" "$(grep -c 'brightness: HEADLESS-1 has no DDC/CI' $LOG)" 1
$H stop
exit $fail
