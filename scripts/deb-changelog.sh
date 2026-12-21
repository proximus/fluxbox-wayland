#!/bin/sh
# deb-changelog.sh VERSION [TEXT] - put an entry for this build on top of
# debian/changelog (in the build tree, not to be committed), so
# dpkg-buildpackage gives the package that version.
set -eu
cd "$(dirname "$0")/.."
VER=$1
TEXT=${2:-Build of $VER.}
{
    printf 'fluxbox-wayland (%s) unstable; urgency=medium\n\n  * %s\n\n -- %s  %s\n\n' \
        "$VER" "$TEXT" 'Samuel Gabrielsson <samuel.gabrielsson@gmail.com>' "$(date -R)"
    cat debian/changelog
} > debian/changelog.new
mv debian/changelog.new debian/changelog
