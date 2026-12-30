#!/bin/sh
# hdr.sh - HDR per monitor (#4): session.screen0.output.<name>.hdr in
# init-wayland. _outputs tells it (hdr: on now, hdrwant: the setting,
# hdrcan: the monitor takes PQ and BT.2020, hdrrenderer: the renderer
# converts to it); a monitor or renderer that cannot is said once in the
# log, and Configuration > Display says so instead of the HDR item. The
# headless monitor does not support HDR: HDR on itself is tested at the desk.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
LOG=$FBWL_RUN/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
of() { $H remote _outputs | awk -F'\t' -v f="$1" '{ for (i=3;i<=NF;i++) if (index($i,f"=")==1) print substr($i,length(f)+2) }' | head -1; }
hdr() { echo "$(of hdr) $(of hdrwant) $(of hdrcan) $(of hdrrenderer)"; }
logged() { grep -c "$1" $LOG; }
CFG=$FBWL_RUN/fbwl-hdrtest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n  [config] (Configuration)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\n' $CFG > $CFG/init
printf '! test\n' > $CFG/init-wayland
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1

check "off by default; the headless monitor cannot, the software renderer neither" "$(hdr)" "0 0 0 0"
check "nothing said while it is not wanted" "$(logged 'HDR: not supported')" 0
check "the menu says the monitor does not support it" "$($H remote _menutree | grep -c '^    HDR: not supported by this monitor$')" 1

printf '! test\nsession.screen0.output.HEADLESS-1.hdr:\ttrue\n' > $CFG/init-wayland
reconfigure
check "wanted: not on, not supported by this monitor" "$(hdr)" "0 1 0 0"
check "said in the log" "$(logged 'HEADLESS-1: HDR: not supported by this monitor')" 1
reconfigure
check "said once" "$(logged 'HEADLESS-1: HDR: not supported by this monitor')" 1
f=$(of frames)
drew() { [ "$(of frames)" -gt "$f" ]; }
$H remote "ToggleToolbarVisible" >/dev/null
check "the monitor goes on drawing as before" "$(wait_until drew && echo yes)" yes
$H remote "ToggleToolbarVisible" >/dev/null

printf '! test\nsession.screen0.output.HEADLESS-1.hdr:\tmaybe\n' > $CFG/init-wayland
reconfigure
check "a value that is none: said" "$(logged 'HEADLESS-1: hdr maybe: true or false')" 1
check "and it is off" "$(of hdrwant)" 0

stopped
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer|runtime error' $LOG)" 0
[ $fail -eq 0 ] && echo "all hdr tests passed"
exit $fail
