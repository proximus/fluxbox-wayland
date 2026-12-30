#!/bin/sh
# spawn.sh - the programs the compositor starts (#72: with posix_spawn, not
# a fork of the compositor): the startup programs (startup-wayland next to
# the init file, the apps file's [startup]), a key's command and the
# remote Exec run with the compositor's environment and working directory,
# in a session of their own, not as its children (left to init, as with a
# double fork), with no signal blocked or ignored (glibc's own, 32 and 33,
# aside: an environment may have them ignored); none of them, and
# nothing it started them with, is left a zombie of the compositor.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
CFG=$FBWL_RUN/fbwl-spawntest
OUT=$CFG/out
rm -rf $CFG; mkdir -p $OUT
# report.sh NAME: what the program has from the compositor (in OUT/NAME),
# then it stays a moment (its parent and session are looked at meanwhile)
cat > $CFG/report.sh <<EOF
#!/bin/sh
st=/proc/\$\$/status
{
    echo "pid=\$\$"
    echo "sid=\$(ps -o sid= -p \$\$ | tr -d ' ')"
    echo "blocked=\$(awk '/^SigBlk:/ {print \$2}' \$st)"
    echo "ignored=\$(awk '/^SigIgn:/ {print \$2}' \$st)"
    echo "display=\$WAYLAND_DISPLAY"
    echo "cwd=\$(pwd -P)"
} > "$OUT/\$1.tmp"
mv "$OUT/\$1.tmp" "$OUT/\$1"
sleep 2
EOF
chmod +x $CFG/report.sh
printf '#!/bin/sh\n%s/report.sh startup\n' $CFG > $CFG/startup-wayland
chmod +x $CFG/startup-wayland
printf '[startup] {%s/report.sh apps}\n' $CFG > $CFG/apps
printf 'Mod1 F2 :Exec %s/report.sh key\n' $CFG > $CFG/keys
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.keyFile: %s/keys\nsession.appsFile: %s/apps\n' $CFG $CFG $CFG > $CFG/init
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
. $FBWL_RUN/fbwl-headless.env
P=$($H pid)
CWD=$(readlink /proc/$P/cwd)

reported() { [ -s "$OUT/$1" ]; }
field() { sed -n "s/^$2=//p" "$OUT/$1"; }
# its parent while it runs (not the compositor: left to init)
parent() { awk '/^PPid:/ {print $2}' /proc/$(field "$1" pid)/status 2>/dev/null; }
zombies() { ps --ppid $P -o stat= | grep -c '^Z'; }
# blocked or ignored signals (a mask of /proc/PID/status) without glibc's
# own, 32 and 33 (bits 31 and 32: its threads' signals, no program's)
signals() { printf '%x\n' $(( 0x$(field "$1" "$2") & ~0x180000000 )); }

I key Mod1+F2
$H remote "Exec $CFG/report.sh remote" >/dev/null
for n in startup apps key remote; do
    check "$n: started" "$(wait_until reported $n && echo yes)" yes
    check "$n: not a child of the compositor" "$([ "$(parent $n)" != "$P" ] && echo yes || echo no)" yes
    check "$n: a session of its own" "$([ "$(field $n sid)" != "$(ps -o sid= -p $P | tr -d ' ')" ] && echo yes || echo no)" yes
    check "$n: no signal blocked" "$(signals $n blocked)" 0
    check "$n: no signal ignored" "$(signals $n ignored)" 0
    check "$n: the compositor's environment" "$(field $n display)" "$WAYLAND_DISPLAY"
    check "$n: its working directory" "$(field $n cwd)" "$CWD"
done
# what started them (setsid) has ended and is reaped
check "no zombie of the compositor" "$(wait_for 0 zombies)" 0
# a program that cannot be found: the shell says so (in the compositor's
# log), the compositor goes on
$H remote "Exec fbwl-no-such-program" >/dev/null
check "a program not found: the compositor runs on" "$($H remote _ping)" pong
check "and leaves no zombie" "$(wait_for 0 zombies)" 0
stopped
check "a clean exit" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer|runtime error' $FBWL_RUN/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all spawn tests passed"
exit $fail
