#!/bin/sh
# ci-test.sh TEST - one test of scripts/ci.sh in its own directory,
# $CI_RUNS/<name> (FBWL_RUN: its compositor's state, log and copy of
# ~/.fluxbox, the test's files), so that tests run side by side
# (scripts/ci.sh -j N). Prints the test's result line; leaves there:
#
#   result   its time, ok, failed, skipped, crashed (yes/no)
#   report   what scripts/ci.sh prints for a failure
#   logs/    its compositors' logs
#
# A failing test's output, logs and screenshots go to $ART/<name>/.
set -u
cd "$(dirname "$0")/.."
t=$1
name=$(basename "$t" .sh)
R=$CI_RUNS/$name
rm -rf "$R"
mkdir -p "$R/logs"
export FBWL_RUN=$R
now() { date +%s.%N; }
since() { awk -v a="$1" -v b="$(now)" 'BEGIN { printf "%.1f", b - a }'; }

start=$(now)
out=$(FBWL_KEEP_LOGS=$R/logs timeout 300 sh "$t" 2>&1) || true
took=$(since $start)
# a compositor the test left running (the next test does not stop it: it
# has its own)
scripts/headless.sh stop >/dev/null 2>&1 || true
# the last compositor's log with the earlier ones of this test
[ -s "$R/fbwl-headless.log" ] && cp "$R/fbwl-headless.log" "$R/logs/compositor-last.log"

ok=$(printf '%s\n' "$out" | grep -c '^ok' || true)
# FAIL lines, and what lifecycle.sh reports in words
bad=$(printf '%s\n' "$out" | grep -cE '^FAIL|STILL RUNNING|COMPOSITOR DIED|SHUTDOWN CRASHED|INHERITED' || true)
skip=$(printf '%s\n' "$out" | grep -c '^skip' || true)
crashed=no
grep -qE 'Assertion|Segmentation|ERROR: AddressSanitizer|runtime error' "$R"/logs/*.log 2>/dev/null && crashed=yes
echo "$took $ok $bad $skip $crashed" > "$R/result"

: > "$R/report"
if [ "$bad" -gt 0 ]; then
    # all of it: tests print what they found around a failure
    printf '%s\n' "$out" | sed 's/^/   | /' >> "$R/report"
fi
if [ $crashed = yes ]; then
    echo "   the compositor crashed or reported an error:" >> "$R/report"
    grep -h -E -A12 'Assertion|Segmentation|ERROR: AddressSanitizer|runtime error' "$R"/logs/*.log | head -40 >> "$R/report"
fi
if [ "$bad" -gt 0 ] || [ $crashed = yes ]; then
    # for the CI's artifacts: the logs and the screenshots the test took
    mkdir -p "$ART/$name"
    printf '%s\n' "$out" > "$ART/$name/output.txt"
    cp "$R"/logs/*.log "$ART/$name/" 2>/dev/null || true
    find "$R" -maxdepth 1 -name 'fbwl*' \( -name '*.ppm' -o -name '*.png' \) -exec cp {} "$ART/$name/" \; 2>/dev/null || true
fi
echo "== $t: $ok ok, $bad failed, $skip skipped ($took s)"
exit 0
