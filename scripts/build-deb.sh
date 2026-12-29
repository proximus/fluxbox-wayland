#!/bin/sh
# build-deb.sh - build the Ubuntu/Debian package in a clean LXD container.
#
#   scripts/build-deb.sh [release]    default release: 26.04
#
# The source is the working tree (tracked and new, non-ignored files). The
# version is 0.1.0+gitYYYYMMDDHHMM.<commit> (scripts/deb-version.sh, as in
# the CI), so every build installs as an upgrade of the previous one. The
# .deb ends up in dist/, with its debug symbols (the -dbgsym .ddeb: for
# backtraces and perf; install it with dpkg -i, apt takes no .ddeb).
# Needs: lxc (LXD) usable by the current user, nothing else on the host.
set -eu
cd "$(dirname "$0")/.."
REL=${1:-26.04}
CT=fbwl-build-$(echo "$REL" | tr -d .)
VER=$(scripts/deb-version.sh)
REV=$(git rev-parse --short HEAD)
SRC=fluxbox-wayland-$VER

if ! lxc info "$CT" >/dev/null 2>&1; then
    echo "creating container $CT (ubuntu:$REL)"
    lxc launch "ubuntu:$REL" "$CT" >/dev/null
    lxc exec "$CT" -- cloud-init status --wait >/dev/null 2>&1 || true
fi
lxc start "$CT" 2>/dev/null || true

echo "building $VER in $CT"
lxc exec "$CT" -- rm -rf /build && lxc exec "$CT" -- mkdir -p "/build/$SRC"
git ls-files -co --exclude-standard -z | xargs -0 tar -cf - | lxc exec "$CT" -- tar -C "/build/$SRC" -xf -
# changelog entry for this build
lxc exec "$CT" -- sh -c "cd /build/$SRC && sh scripts/deb-changelog.sh '$VER' 'Build of commit $REV.'"
lxc exec "$CT" --env DEBIAN_FRONTEND=noninteractive -- sh -c "
    set -e
    apt-get update -qq
    apt-get install -y -qq --no-install-recommends build-essential dpkg-dev >/dev/null
    cd /build/$SRC
    apt-get build-dep -y -qq ./ >/dev/null
    dpkg-buildpackage -us -uc -b > /build/build.log 2>&1 || { tail -40 /build/build.log; exit 1; }
"
mkdir -p dist
for f in $(lxc exec "$CT" -- sh -c 'cd /build && ls *.deb *.ddeb *.buildinfo *.changes 2>/dev/null'); do
    lxc file pull "$CT/build/$f" dist/
done
lxc exec "$CT" -- cat /build/build.log > "dist/fluxbox-wayland_${VER}_build.log"
ls -l dist/*"$VER"*
