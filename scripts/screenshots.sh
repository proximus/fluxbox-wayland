#!/bin/sh
# screenshots.sh - the screenshots in docs/screenshots, made in a headless
# session (1600x900) with some of the bundled fluxbox styles: terminals with
# tabs, the root menu, the toolbar with iconbar and clock, and gkrellm in
# the slit (when installed).
#
#   scripts/screenshots.sh [STYLE...]   (default: the README's screenshots)
#
# Needs a build (build/), foot, grim and htop; gkrellm and xterm are used
# when they are there. Writes docs/screenshots/<style>.png.
set -e
cd "$(dirname "$0")/.."
H=scripts/headless.sh
OUT=docs/screenshots
mkdir -p $OUT
STYLES=${*:-"BlueNight Emerge zimek_darkblue Flux"}
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./${BUILD:-build}/tests/fbwl-input "$@"; }
R() { $H remote "$@" >/dev/null; }
CFG=/tmp/fbwl-shots
rm -rf $CFG; mkdir -p $CFG

cat > $CFG/menu <<'EOF'
[begin] (fluxbox-wayland)
[exec] (Terminal) {foot}
[exec] (Web browser) {firefox}
[exec] (File manager) {thunar}
[separator]
[submenu] (Styles)
  [stylesdir] (data/styles)
[end]
[config] (Configuration)
[workspaces] (Workspaces)
[separator]
[reconfig] (Reconfigure)
[exit] (Exit)
[end]
EOF
cat > $CFG/keys <<'EOF'
OnDesktop Mouse3 :RootMenu
OnTitlebar Mouse1 :StartMoving
Mod1 Tab :NextWindow {groups} (workspace=[current])
EOF
# what the keys terminal shows: a part of a real keys file
SHOWKEYS=$PWD/tests/data/fluxbox/keys

for style in $STYLES; do
    [ -e data/styles/$style ] || { echo "no style $style"; continue; }
    cat > $CFG/init <<EOF
session.menuFile: $CFG/menu
session.keyFile: $CFG/keys
session.styleFile: $PWD/data/styles/$style
session.screen0.workspaces: 4
session.screen0.workspaceNames: Main,Web,Mail,Music
session.screen0.output.HEADLESS-1.mode: 1600x900
session.screen0.toolbar.tools: prevworkspace, workspacename, nextworkspace, iconbar, clock
session.screen0.strftimeFormat: %a %d %b  %H:%M
session.screen0.iconbar.mode: {static groups} (workspace)
session.screen0.slit.placement: RightCenter
session.screen0.windowPlacement: RowSmartPlacement
EOF
    FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || { echo "compositor did not start"; exit 1; }
    sleep 0.8
    # a terminal with htop, the keys file as a second tab
    $H run "foot -T htop -W 100x28 htop"; sleep 1.2
    $H run "foot -T keys -W 100x28 sh -c 'grep -v \"^#\" $SHOWKEYS | grep . | head -40; sleep 1d'"; sleep 1.2
    # one tab group (in keys' window, focused last), moved to the top left,
    # htop's tab shown
    R "Attach (title=htop|keys)"; sleep 0.5
    R "MoveTo 40 40"; R "NextTab"; sleep 0.3
    # a shell with the styles
    $H run "foot -T 'styles - fluxbox-wayland' -W 72x16 sh -c 'cd data/styles; printf \"\$ ls data/styles\\n\"; ls -C; printf \"\\n\$ \"; sleep 1d'"; sleep 1.2
    R "MoveTo 760 470"
    # an X11 program through XWayland, gkrellm in the slit
    if command -v xterm >/dev/null; then
        $H run "xterm -T 'xterm (X11)' -geometry 60x12 -e sh -c 'echo X11 through XWayland; sleep 1d'"; sleep 1.5
        R "MoveTo 900 60"
    fi
    if command -v gkrellm >/dev/null; then
        # with a neutral host name (it shows it at the top) where possible
        if [ "$(id -u)" = 0 ] && command -v unshare >/dev/null; then
            $H run "unshare -u sh -c 'hostname desktop; exec gkrellm -w'"
        else
            $H run "gkrellm -w"
        fi
        sleep 2.5
    fi
    # the tab group focused again: a click on its titlebar
    I move 400 50 click 1; sleep 0.3
    # the root menu, opened with a right click on the desktop
    I move 640 620 click 3; sleep 0.6
    I move 700 650; sleep 0.3
    $H shot $OUT/$style.png
    echo "$OUT/$style.png"
    $H stop >/dev/null 2>&1; sleep 0.5
done
