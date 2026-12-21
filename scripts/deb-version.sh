#!/bin/sh
# deb-version.sh - the Debian package version of this build:
#
#   scripts/deb-version.sh            0.1.0+gitYYYYMMDDHHMM.<commit>
#   scripts/deb-version.sh v0.2.0     0.2.0 (a release tag)
#
# The base version is the top entry of debian/changelog. The commit is
# $GITHUB_SHA in the CI (its container has no git), else git's HEAD, with
# ".dirty" for uncommitted changes. Every build is an upgrade of the one
# before (the date comes first).
set -eu
cd "$(dirname "$0")/.."
case "${1:-}" in
v[0-9]*) echo "${1#v}"; exit 0 ;;
esac
BASE=$(sed -n '1s/^fluxbox-wayland (\([^)+]*\).*/\1/p' debian/changelog)
if [ -n "${GITHUB_SHA:-}" ]; then
    REV=$(printf %s "$GITHUB_SHA" | cut -c1-7)
else
    REV=$(git rev-parse --short HEAD)
    git diff --quiet HEAD -- . 2>/dev/null || REV="$REV.dirty"
fi
echo "$BASE+git$(date -u +%Y%m%d%H%M).$REV"
