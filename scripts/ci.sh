#!/bin/sh
# ci.sh - build fluxbox-wayland and run all tests on a fresh Ubuntu 26.04
# (as root, e.g. in the GitHub Actions container or a new LXD container).
# The headless tests run the compositor on a virtual output; XWayland, foot
# and D-Bus come from the distribution.
#
#   scripts/ci.sh            install, build, test
#   scripts/ci.sh --no-deps  build and test only
set -eu
cd "$(dirname "$0")/.."
export DEBIAN_FRONTEND=noninteractive

if [ "${1:-}" != --no-deps ]; then
    apt-get update -qq
    apt-get install -y -qq --no-install-recommends build-essential dpkg-dev >/dev/null
    apt-get build-dep -y -qq ./ >/dev/null
    # what the tests use besides the compositor
    apt-get install -y -qq --no-install-recommends \
        foot xwayland x11-utils x11-xserver-utils grim python3 dbus dbus-bin systemd \
        fluxbox fonts-dejavu-core gdb hicolor-icon-theme >/dev/null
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

meson setup build --wipe >/dev/null 2>&1 || meson setup build >/dev/null
ninja -C build

fail=0
echo "== unit tests"
./build/tests/test_core | tail -1 || fail=1
./build/tests/test_core | grep -q " 0 failures" || fail=1

for t in tests/*.sh; do
    out=$(timeout 300 sh "$t" 2>&1) || true
    ok=$(echo "$out" | grep -c '^ok' || true)
    # FAIL lines, and what lifecycle.sh reports in words
    bad=$(echo "$out" | grep -cE '^FAIL|STILL RUNNING|COMPOSITOR DIED|SHUTDOWN CRASHED|INHERITED' || true)
    skip=$(echo "$out" | grep -c '^skip' || true)
    echo "== $t: $ok ok, $bad failed, $skip skipped"
    if [ "$bad" -gt 0 ]; then
        # all of it: tests print what they found around a failure
        echo "$out" | sed 's/^/   | /'
        fail=1
    fi
    if grep -qE 'Assertion|Segmentation|ERROR: AddressSanitizer|runtime error' /tmp/fbwl-headless.log 2>/dev/null; then
        echo "   the compositor crashed or reported an error:"
        grep -E -A8 'Assertion|Segmentation|ERROR: AddressSanitizer|runtime error' /tmp/fbwl-headless.log | head -20
        fail=1
    fi
done
scripts/headless.sh stop >/dev/null 2>&1 || true
[ $fail -eq 0 ] && echo "== all tests passed" || echo "== FAILED"
exit $fail
