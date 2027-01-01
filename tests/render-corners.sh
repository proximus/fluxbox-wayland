#!/bin/sh
# render-corners.sh - the rounded clip of the bundled wlroots' render pass
# (round corners of textures and rectangles, subprojects/README.md) drawn by
# the pixman renderer: tests/render-corners reads each picture back. With a
# GPU: WLR_RENDERER=gles2 or vulkan build/tests/render-corners.
cd "$(dirname "$0")/.."
B=${BUILD:-build}
if [ ! -x $B/tests/render-corners ]; then
    echo "skip render-corners: not built (the system's wlroots)"
    exit 0
fi
WLR_RENDERER=pixman ./$B/tests/render-corners
rc=$?
[ $rc -eq 77 ] && exit 0
exit $rc
