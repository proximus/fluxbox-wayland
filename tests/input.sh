#!/bin/sh
# input.sh - keyboard settings in init-wayland (session.keyboard.*): the
# layout before XKB_DEFAULT_* before the system's, the repeat rate and
# delay (also on Reconfigure, also for keyboards that are already there),
# virtual keyboards keep the keymap they send; a real keyboard (that of a
# nested fluxbox-wayland on the Wayland backend) gets the layout, a new one
# on Reconfigure, the default for one that does not compile. (Pointer and
# touchpad settings need libinput devices: unit tests only.)
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
setting() { $H remote _input | grep '^settings' | tr '\t' '\n' | sed -n "s/^$1=//p"; }
kbd() { $H remote _input | grep '^keyboard' | head -1 | tr '\t' '\n' | sed -n "s/^$1=//p"; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
CFG=$FBWL_RUN/fbwl-inputtest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.keyFile: %s/keys\n' $CFG $CFG > $CFG/init
printf 'session.keyboard.layout: de\nsession.keyboard.variant: nodeadkeys\nsession.keyboard.options: ctrl:nocaps\n' > $CFG/init-wayland
printf 'session.keyboard.repeatRate: 33\nsession.keyboard.repeatDelay: 250\n' >> $CFG/init-wayland
XKB_DEFAULT_LAYOUT=fr FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
. $FBWL_RUN/fbwl-headless.env

check "init-wayland's layout (before XKB_DEFAULT_LAYOUT)" "$(setting layout) $(setting variant) $(setting options)" "de nodeadkeys ctrl:nocaps"
check "from init-wayland" "$(setting source)" init-wayland
check "repeat rate and delay" "$(setting rate) $(setting delay)" "33 250"

# a virtual keyboard (it brings its own keymap): the repeat settings, its keymap
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input wait 6000 & K=$!
wait_for 1 virtual_keyboards >/dev/null
check "a virtual keyboard" "$(kbd virtual)" 1
check "it keeps its own keymap" "$(kbd layout)" "its own keymap"
check "it repeats as set" "$(kbd rate) $(kbd delay)" "33 250"

# Reconfigure: new settings, also for the keyboard that is there
printf 'session.keyboard.layout: se\nsession.keyboard.repeatRate: 50\nsession.keyboard.repeatDelay: 400\n' > $CFG/init-wayland
reconfigure
check "Reconfigure: the new layout" "$(setting layout) $(setting variant)" "se "
check "and the keyboard that is there repeats anew" "$(kbd rate) $(kbd delay)" "50 400"
kill $K 2>/dev/null; wait $K 2>/dev/null; wait_for 0 virtual_keyboards >/dev/null

# nothing in init-wayland: XKB_DEFAULT_LAYOUT (the compositor's environment)
: > $CFG/init-wayland
reconfigure
check "without a setting: the environment's layout" "$(setting layout) $(setting source)" "fr environment"
check "and the default repeat" "$(setting rate) $(setting delay)" "25 600"

# a real keyboard: a fluxbox-wayland nested in this one (Wayland backend)
NC=$CFG/nested
mkdir -p $NC
printf 'session.menuFile: %s/menu\n' $NC > $NC/init
printf 'session.keyboard.layout: de\nsession.keyboard.variant: nodeadkeys\n' > $NC/init-wayland
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input wait 20000 & K=$! # the outer seat needs a keyboard
wait_for 1 virtual_keyboards >/dev/null
NBIN=./$B/fluxbox-wayland
WAYLAND_DISPLAY=$WAYLAND_DISPLAY WLR_BACKENDS=wayland WLR_RENDERER=pixman FBWL_TRAY=0 FBWL_LOGIND=0 \
    FBWL_ALLOW_REMOTE=1 XKB_DEFAULT_LAYOUT= setsid $NBIN -no-xwayland -rc $NC/init > $NC/log 2>&1 < /dev/null &
NP=$!
nested_runs() { grep -q 'running on WAYLAND_DISPLAY' $NC/log; }
WAIT_FOR=6 wait_until nested_runs
N=$(sed -n 's/.*running on WAYLAND_DISPLAY=\([^ ]*\).*/\1/p' $NC/log | head -1)
NR() { FLUXBOX_SOCKET=$XDG_RUNTIME_DIR/fluxbox-wayland.$N.sock ./$B/fluxbox-remote-wayland "$@"; }
# the nested one reconfigured: done when its _reloads counts it
nreconfigure() { _n=$(NR _reloads); NR Reconfigure >/dev/null; wait_for "$((_n + 1))" NR _reloads >/dev/null; }
nkbd() { NR _input | grep '^keyboard' | head -1 | tr '\t' '\n' | sed -n "s/^$1=//p"; }
check "a real keyboard (nested)" "$(nkbd virtual)" 0
check "it gets the layout" "$(nkbd layout)" "de(nodeadkeys) from init-wayland"
printf 'session.keyboard.layout: us\nsession.keyboard.variant: intl\n' > $NC/init-wayland
nreconfigure
check "Reconfigure: the new layout on it" "$(nkbd layout)" "us(intl) from init-wayland"
printf 'session.keyboard.layout: nosuchlayout\n' > $NC/init-wayland
nreconfigure
check "a layout that does not compile: the default" "$(nkbd layout)" "us (default: the layout failed)"
check "and an error in the log" "$(grep -c "keyboard layout 'nosuchlayout'" $NC/log)" 1
printf 'session.keyboard.layout: se\nsession.keyboard.keymapFile: %s/nosuch.xkb\n' $NC > $NC/init-wayland
nreconfigure
check "a keymapFile that cannot be read: the layout" "$(nkbd layout)" "se from init-wayland"
check "and an error" "$(grep -c 'session.keyboard.keymapFile .* could not be read' $NC/log)" 1
kill $NP 2>/dev/null; wait $NP 2>/dev/null
kill $K 2>/dev/null; wait $K 2>/dev/null
check "the nested one ended cleanly" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer|runtime error' $NC/log)" 0

$H stop >/dev/null 2>&1
check "no crash" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer|runtime error' $FBWL_RUN/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all input tests passed"
exit $fail
