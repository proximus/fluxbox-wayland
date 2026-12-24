#!/bin/sh
# winlist.sh - the window lists (the workspace menu's workspaces, ClientMenu)
# have an item for each tab, not only each window's active one; choosing one
# shows that tab.
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
CFG=/tmp/fbwl-winlisttest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n  [workspaces] (Workspaces)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.screen0.workspaces: 2\n' $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true; sleep 0.5
. /tmp/fbwl-headless.env
for t in firefox gentoo terminal; do CSD_TITLE=$t WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/csd-client 60 0 & sleep 0.4; done
$H remote "Attach (class=csd)" >/dev/null; sleep 0.3
check "one window with three tabs" "$($H remote _windows | grep -c 'tabs=3')" 1
ws1=$($H remote _menutree | sed -n '/^  Workspace 1\//,/^  [^ ]/p' | sed -n 's/^    //p' | grep -v '^--' | sort | tr '\n' ' ')
check "workspace 1 in the menu: each tab" "$ws1" "firefox gentoo terminal "
kill $(jobs -p) 2>/dev/null
$H stop >/dev/null 2>&1; sleep 0.5
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer' /tmp/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all window list tests passed"
exit $fail
