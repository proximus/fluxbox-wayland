#!/bin/sh
# renderer.sh - session.renderer in init-wayland (Configuration > Display >
# Renderer): the renderer it names is used, one that cannot be created falls
# back to the automatic choice (a menu choice must never leave a black
# screen), WLR_RENDERER wins, and the menu saves the choice.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
LOG=$FBWL_RUN/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
CFG=$FBWL_RUN/fbwl-renderertest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n  [config] (Configuration)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\n' $CFG > $CFG/init
start() { FBWL_ARGS="-rc $CFG/init" RENDERER=${1:-config} $H start >/dev/null 2>&1 || true; sleep 0.5; }

printf 'session.renderer: pixman\n' > $CFG/init-wayland
start
check "session.renderer pixman is used" "$(grep -c 'using the pixman renderer (session.renderer)' $LOG)" 1
$H stop

# a renderer that cannot be created here (no Vulkan device, or no access)
printf 'session.renderer: nosuchrenderer\n' > $CFG/init-wayland
start
check "an unknown value means automatic" "$(grep -c 'session.renderer' $LOG)" 0
check "and the compositor runs" "$($H remote _ping)" pong
$H stop
printf 'session.renderer: vulkan\n' > $CFG/init-wayland
start
if grep -q 'using the vulkan renderer (session.renderer)' $LOG; then
    echo "skip Vulkan works here: the fallback is not tested"
else
    check "an unusable renderer falls back to the automatic choice" \
          "$(grep -c 'the renderer vulkan from session.renderer could not be created' $LOG)" 1
fi
check "the compositor runs" "$($H remote _ping)" pong
$H stop

# without a GPU (the CI): the automatic choice starts with software
# rendering, an explicitly requested hardware renderer exits with an error
if ls /dev/dri/renderD* >/dev/null 2>&1; then
    echo "skip a GPU here: the fallback without one is not tested"
else
    : > $CFG/init-wayland
    start
    check "no GPU, automatic: software rendering" "$(grep -c 'using software (pixman) rendering' $LOG)" 1
    check "and the compositor runs" "$($H remote _ping)" pong
    $H stop
    start gles2
    check "no GPU, WLR_RENDERER=gles2: an error" \
          "$(grep -c 'the renderer requested with WLR_RENDERER=gles2 could not be created' $LOG)" 1
    check "and no compositor (WLR_RENDERER must work)" "$($H running)" ended
    $H stop
fi

# WLR_RENDERER wins over the setting
start pixman
check "WLR_RENDERER wins" "$(grep -c 'using the pixman renderer (WLR_RENDERER)' $LOG)" 1

# the menu saves the choice in init-wayland, the rest of the file is kept
printf '! mine\nsession.renderer: pixman\n' > $CFG/init-wayland
$H stop; start pixman
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
$H remote RootMenu >/dev/null; sleep 0.3
# Display: Resolution, Refresh rate, Scale, Renderer
I key c; I key Right; I key d; I key Right; I key End; I key Right; I key a; I key Return; sleep 0.5
check "Automatic saved" "$(sed -n 's/^session.renderer:[[:space:]]*//p' $CFG/init-wayland)" auto
check "the rest of init-wayland is kept" "$(head -1 $CFG/init-wayland)" "! mine"
I key Escape
$H stop
exit $fail
