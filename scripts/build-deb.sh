#!/bin/sh
# build-deb.sh - build the Ubuntu/Debian package in a clean LXD container.
#
#   scripts/build-deb.sh [release]    default release: 26.04
#
# The source is the working tree (tracked and new, non-ignored files). The
# version is 0.1.0+gitYYYYMMDDHHMM.<commit>, so every build installs as an
# upgrade of the previous one. The .deb ends up in dist/.
# Needs: lxc (LXD) usable by the current user, nothing else on the host.
set -eu
cd "$(dirname "$0")/.."
REL=${1:-26.04}
CT=fbwl-build-$(echo "$REL" | tr -d .)
BASE=$(sed -n '1s/^fluxbox-wayland (\([^)+]*\).*/\1/p' debian/changelog)
REV=$(git rev-parse --short HEAD)
git diff --quiet HEAD -- . 2>/dev/null || REV="$REV.dirty"
VER="$BASE+git$(date -u +%Y%m%d%H%M).$REV"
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
lxc exec "$CT" -- sh -c "cd /build/$SRC && { printf 'fluxbox-wayland (%s) unstable; urgency=medium\n\n  * Build of commit %s.\n\n -- %s  %s\n\n' '$VER' '$REV' 'Samuel Gabrielsson <samuel.gabrielsson@gmail.com>' \"\$(date -R)\"; cat debian/changelog; } > debian/changelog.new && mv debian/changelog.new debian/changelog"
lxc exec "$CT" --env DEBIAN_FRONTEND=noninteractive -- sh -c "
    set -e
    apt-get update -qq
    apt-get install -y -qq --no-install-recommends build-essential dpkg-dev >/dev/null
    cd /build/$SRC
    apt-get build-dep -y -qq ./ >/dev/null
    dpkg-buildpackage -us -uc -b > /build/build.log 2>&1 || { tail -40 /build/build.log; exit 1; }
"
mkdir -p dist
for f in $(lxc exec "$CT" -- sh -c 'cd /build && ls *.deb *.buildinfo *.changes 2>/dev/null'); do
    lxc file pull "$CT/build/$f" dist/
done
lxc exec "$CT" -- cat /build/build.log > "dist/fluxbox-wayland_${VER}_build.log"
ls -l dist/*"$VER"*
