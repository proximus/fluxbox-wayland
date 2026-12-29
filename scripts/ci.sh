#!/bin/sh
# ci.sh - build fluxbox-wayland and run all tests on a fresh Ubuntu 26.04
# (as root, e.g. in the GitHub Actions container or a new LXD container).
# The headless tests run the compositor on a virtual output; XWayland, foot
# and D-Bus come from the distribution.
#
#   scripts/ci.sh            install, build, test
#   scripts/ci.sh --no-deps  build and test only
#   scripts/ci.sh --wipe     build from scratch (a build there is used as it is:
#                            ninja picks up what changed; the CI starts fresh)
#
# Each test's time is in its line; the slowest ones and the whole run's at
# the end.
#
# SANITIZE=1: the AddressSanitizer/UBSan build (build-asan) instead of the
# release build. For a failing test its compositor logs and screenshots are
# collected in ci-artifacts/<test>/ (ARTIFACTS=DIR to put them elsewhere).
set -eu
cd "$(dirname "$0")/.."
export DEBIAN_FRONTEND=noninteractive
deps=yes
wipe=
for a in "$@"; do
    case "$a" in
    --no-deps) deps=no ;;
    --wipe) wipe=--wipe ;;
    *) echo "usage: $0 [--no-deps] [--wipe]" >&2; exit 2 ;;
    esac
done
now() { date +%s.%N; }
since() { awk -v a="$1" -v b="$(now)" 'BEGIN { printf "%.1f", b - a }'; }
run_start=$(now)

if [ $deps = yes ]; then
    apt-get update -qq
    apt-get install -y -qq --no-install-recommends build-essential dpkg-dev >/dev/null
    apt-get build-dep -y -qq ./ >/dev/null
    # what the tests use besides the compositor
    apt-get install -y -qq --no-install-recommends \
        foot xwayland x11-utils x11-xserver-utils xclip grim wlr-randr python3 dbus dbus-bin systemd \
        fluxbox fonts-dejavu-core gdb hicolor-icon-theme pulseaudio pulseaudio-utils >/dev/null
fi

# the tests run like a user would: a runtime directory and a ~/.fluxbox,
# here the test configuration (tests/data/fluxbox: fluxbox' stock keys and
# usual settings) when there is none
export XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-/tmp/fbwl-ci-runtime}
mkdir -p "$XDG_RUNTIME_DIR" && chmod 700 "$XDG_RUNTIME_DIR"
if [ ! -e "$HOME/.fluxbox" ]; then
    mkdir -p "$HOME/.fluxbox"
    cp tests/data/fluxbox/* "$HOME/.fluxbox/"
fi

if [ "${SANITIZE:-0}" = 1 ]; then
    export BUILD=build-asan
    if [ -n "$wipe" ] || [ ! -f $BUILD/build.ninja ]; then
        meson setup $BUILD $wipe -Db_sanitize=address,undefined -Db_lundef=false >/dev/null 2>&1 ||
            meson setup $BUILD -Db_sanitize=address,undefined -Db_lundef=false >/dev/null
    fi
    # leaks of the libraries (fontconfig, pango, ...) at exit are not ours:
    # memory errors and undefined behaviour only; abort on the first so the
    # test sees the compositor gone and the log says where
    export ASAN_OPTIONS=detect_leaks=0:abort_on_error=1:print_summary=1
    export UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1
else
    export BUILD=build
    if [ -n "$wipe" ] || [ ! -f $BUILD/build.ninja ]; then
        meson setup $BUILD $wipe >/dev/null 2>&1 || meson setup $BUILD >/dev/null
    fi
fi
build_start=$(now)
ninja -C $BUILD
echo "== build: $(since $build_start) s"
ART=${ARTIFACTS:-ci-artifacts}
rm -rf "$ART"

fail=0
times=$(mktemp)
echo "== unit tests"
./$BUILD/tests/test_core | tail -1 || fail=1
./$BUILD/tests/test_core | grep -q " 0 failures" || fail=1

for t in tests/*.sh; do
    name=$(basename "$t" .sh)
    logs=/tmp/fbwl-ci-logs/$name
    rm -rf "$logs"
    : > /tmp/fbwl-headless.log # not the last test's log for this one
    touch /tmp/fbwl-ci-stamp
    t_start=$(now)
    out=$(FBWL_KEEP_LOGS=$logs timeout 300 sh "$t" 2>&1) || true
    took=$(since $t_start)
    echo "$took $t" >> "$times"
    # the last compositor's log with the earlier ones of this test
    if [ -s /tmp/fbwl-headless.log ]; then
        mkdir -p "$logs"
        cp /tmp/fbwl-headless.log "$logs/compositor-last.log"
    fi
    ok=$(echo "$out" | grep -c '^ok' || true)
    # FAIL lines, and what lifecycle.sh reports in words
    bad=$(echo "$out" | grep -cE '^FAIL|STILL RUNNING|COMPOSITOR DIED|SHUTDOWN CRASHED|INHERITED' || true)
    skip=$(echo "$out" | grep -c '^skip' || true)
    echo "== $t: $ok ok, $bad failed, $skip skipped ($took s)"
    crashed=no
    if [ -d "$logs" ] && grep -qE 'Assertion|Segmentation|ERROR: AddressSanitizer|runtime error' "$logs"/*.log 2>/dev/null; then
        crashed=yes
    fi
    if [ "$bad" -gt 0 ]; then
        # all of it: tests print what they found around a failure
        echo "$out" | sed 's/^/   | /'
        fail=1
    fi
    if [ $crashed = yes ]; then
        echo "   the compositor crashed or reported an error:"
        grep -h -E -A12 'Assertion|Segmentation|ERROR: AddressSanitizer|runtime error' "$logs"/*.log | head -40
        fail=1
    fi
    if [ "$bad" -gt 0 ] || [ $crashed = yes ]; then
        # for the CI's artifacts: the logs and the screenshots the test took
        mkdir -p "$ART/$name"
        echo "$out" > "$ART/$name/output.txt"
        [ -d "$logs" ] && cp "$logs"/*.log "$ART/$name/" 2>/dev/null || true
        find /tmp -maxdepth 1 -name 'fbwl*' \( -name '*.ppm' -o -name '*.png' \) -newer /tmp/fbwl-ci-stamp \
            -exec cp {} "$ART/$name/" \; 2>/dev/null || true
    fi
done
scripts/headless.sh stop >/dev/null 2>&1 || true
echo "== the slowest tests:"
sort -rn "$times" | head -10 | awk '{ printf "   %6.1f s  %s\n", $1, $2 }'
echo "== tests: $(awk '{ s += $1 } END { printf "%.1f", s }' "$times") s, the whole run: $(since $run_start) s"
rm -f "$times"
[ $fail -eq 0 ] && echo "== all tests passed" || echo "== FAILED"
exit $fail
