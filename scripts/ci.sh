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
#   scripts/ci.sh -j N       N tests side by side (default 1), each with its
#                            own compositor and files (scripts/ci-test.sh)
#
# Each test's time is in its line (in the order they end); the slowest ones,
# the failures in full and the whole run's time at the end.
#
# SANITIZE=1: the AddressSanitizer/UBSan build (build-asan) instead of the
# release build. For a failing test its compositor logs and screenshots are
# collected in ci-artifacts/<test>/ (ARTIFACTS=DIR to put them elsewhere).
set -eu
cd "$(dirname "$0")/.."
export DEBIAN_FRONTEND=noninteractive
deps=yes
wipe=
jobs=1
usage() { echo "usage: $0 [--no-deps] [--wipe] [-j N]" >&2; exit 2; }
while [ $# -gt 0 ]; do
    case "$1" in
    --no-deps) deps=no ;;
    --wipe) wipe=--wipe ;;
    -j) [ $# -ge 2 ] || usage; jobs=$2; shift ;;
    -j*) jobs=${1#-j} ;;
    *) usage ;;
    esac
    shift
done
case "$jobs" in ''|*[!0-9]*|0) usage ;; esac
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

# each test in its own directory (scripts/ci-test.sh), N side by side
export CI_RUNS=/tmp/fbwl-ci-runs ART
rm -rf "$CI_RUNS"
mkdir -p "$CI_RUNS"
ls tests/*.sh | xargs -P "$jobs" -n 1 sh scripts/ci-test.sh
for t in tests/*.sh; do
    R=$CI_RUNS/$(basename "$t" .sh)
    if [ ! -s "$R/result" ]; then
        echo "== $t: no result"
        fail=1
        continue
    fi
    read -r took ok bad skip crashed < "$R/result"
    echo "$took $t" >> "$times"
    if [ "$bad" -gt 0 ] || [ "$crashed" = yes ]; then
        echo "== $t: $ok ok, $bad failed, $skip skipped ($took s)"
        cat "$R/report"
        fail=1
    fi
done
echo "== the slowest tests:"
sort -rn "$times" | head -10 | awk '{ printf "   %6.1f s  %s\n", $1, $2 }'
echo "== tests: $(awk '{ s += $1 } END { printf "%.1f", s }' "$times") s, the whole run: $(since $run_start) s"
rm -f "$times"
[ $fail -eq 0 ] && echo "== all tests passed" || echo "== FAILED"
exit $fail
