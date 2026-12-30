#!/bin/sh
# preload.sh - libraries the session preloads for its programs
# (LD_PRELOAD, e.g. gtk3-nocsd) are not loaded into the compositor, which
# starts itself again without them; the programs it starts get them back;
# FBWL_KEEP_LD_PRELOAD=1 keeps them.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
CFG=$FBWL_RUN/fbwl-preloadtest
rm -rf $CFG; mkdir -p $CFG
# a harmless library the compositor does not load otherwise
LIB=$(ldconfig -p | awk '/libdl\.so\.2 / { print $NF; exit }')
[ -n "$LIB" ] || { echo "skip no libdl.so.2"; exit 0; }
printf 'Mod1 F2 :Exec true\n' > $CFG/keys
printf 'session.keyFile: %s/keys\nsession.screen0.allowRemoteActions: true\n' $CFG > $CFG/init
# the sanitizer build (SANITIZE=1): ASan wants its runtime first, before
# any preloaded library; that is what this test is about
export ASAN_OPTIONS="${ASAN_OPTIONS:+$ASAN_OPTIONS:}verify_asan_link_order=0"
comp() { pgrep -f "fluxbox-wayland -d.*$CFG/init" | head -1; }

LD_PRELOAD=$LIB FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1; sleep 0.5
P=$(comp)
check "the compositor runs (started again)" "$([ -n "$P" ] && echo running)" running
check "without the preloaded library" "$(grep -c "$(basename $LIB)" /proc/$P/maps)" 0
check "started again without LD_PRELOAD" "$(tr '\0' '\n' < /proc/$P/environ | grep -c '^LD_PRELOAD=')" 0
$H remote "Exec sh -c 'echo \"\$LD_PRELOAD\" > $CFG/child'" >/dev/null; sleep 0.5
check "a program it starts gets it back" "$(cat $CFG/child 2>/dev/null)" "$LIB"
$H stop

FBWL_KEEP_LD_PRELOAD=1 LD_PRELOAD=$LIB FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1; sleep 0.5
P=$(comp)
check "FBWL_KEEP_LD_PRELOAD=1: kept" "$(grep -c "$(basename $LIB)" /proc/$P/maps | awk '{ print ($1 > 0) }')" 1
$H stop
exit $fail
