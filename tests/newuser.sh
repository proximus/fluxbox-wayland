#!/bin/sh
# newuser.sh - a new user (#57): started like a login (no -rc) with an empty
# home, ~/.fluxbox gets the default init, keys and menu; a file that is
# there is never written over. The root menu's Applications lists the
# installed programs (desktop entries) by category, a program starts from
# it, and one installed while running shows the next time it opens. The
# monitors' scale is automatic without a setting (1 on a headless output,
# which has no size).
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
T=$FBWL_RUN/fbwl-newuser
rm -rf $T; mkdir -p $T/home $T/sys/applications
export HOME=$T/home XDG_DATA_HOME=$T/home/.local/share XDG_DATA_DIRS=$T/sys XDG_CURRENT_DESKTOP=fluxbox LANG=C
# the programs of the entries (an entry whose program is missing is not shown)
mkdir -p $T/bin
for p in editor plain newgame wine; do printf '#!/bin/sh\n' > $T/bin/$p; chmod +x $T/bin/$p; done
export PATH=$T/bin:$PATH
unset LC_ALL LC_MESSAGES FLUXBOX_TERMINAL
entry() { # file name category exec [more]
    printf '[Desktop Entry]\nType=Application\nName=%s\nCategories=%s\nExec=%s\n%b' "$2" "$3" "$4" "$5" > "$1"
}
entry $T/sys/applications/launcher.desktop "Test Launcher" "Utility;" "sh -c \"echo started > $T/started\" %U"
entry $T/sys/applications/editor.desktop "Editor" "Development;IDE;" "editor %F"
entry $T/sys/applications/plain.desktop "Plain" "" "plain"
entry $T/sys/applications/gnomeonly.desktop "Gnome Only" "Utility;" "gnomeonly" "OnlyShowIn=GNOME;\n"
entry $T/sys/applications/nodisplay.desktop "Hidden Helper" "Utility;" "helper" "NoDisplay=true\n"
entry $T/sys/applications/uninstalled.desktop "Uninstalled" "Utility;" "uninstalled --x"
# Wine's entries for Windows programs: no category, in Wine's folders
mkdir -p "$XDG_DATA_HOME/applications/wine/Programs/Old Game"
entry "$XDG_DATA_HOME/applications/wine/Programs/Old Game/Old Game.desktop" "Old Game" "" \
    "env WINEPREFIX=\"$T/prefix\" wine C:\\\\\\\\game.exe"

. tests/lib/wait.sh
. tests/lib/fbwl.sh
# the files are written, read and the menus made before the compositor
# runs (start returns then); keys are done when fbwl-input returns
menu() { $H remote _menu; }
started() { cat $T/started 2>/dev/null; }

NORC=1 $H start >/dev/null 2>&1 || true
check "~/.fluxbox has init, keys and menu" "$(ls $HOME/.fluxbox | tr '\n' ' ')" "init keys menu "
check "the menu file: with Applications" "$(grep -c '^ *\[applications\] (Applications)' $HOME/.fluxbox/menu)" 1
check "the keys file: fluxbox' bindings" "$(grep -c '^Mod1 Tab :NextWindow' $HOME/.fluxbox/keys)" 1
check "the compositor reads them" "$(grep -c 'keys file .* not found' $FBWL_RUN/fbwl-headless.log)" 0
tree=$($H remote _menutree)
check "the root menu: Terminal first, Applications" "$(echo "$tree" | head -3 | tr '\n' '|')" "Terminal|Run...|Applications/|"
apps=$(echo "$tree" | sed -n '/^Applications\//,/^[^ ]/p' | sed '$d')
check "Applications: by category, Wine, Other last" "$(echo "$apps" | grep '^  [^ ]' | tr '\n' '|')" \
    "  Development/|  Accessories/|  Wine/|  Other/|"
check "Wine: its programs in their folders" "$(echo "$apps" | sed -n '/^  Wine\//,/^  [^ ]/p' | grep '^    ' | tr '\n' '|')" \
    "    Old Game/|      Old Game|"
check "Accessories: the launcher, not OnlyShowIn=GNOME, NoDisplay or a program not installed" \
    "$(echo "$apps" | sed -n '/^  Accessories\//,/^  [^ ]/p' | grep '^    ' | tr '\n' '|')" "    Test Launcher|"
check "Other: no category" "$(echo "$apps" | sed -n '/^  Other\//,$p' | grep '^    ' | tr '\n' '|')" "    Plain|"

# a program starts from it: Applications -> Accessories -> Test Launcher
$H remote RootMenu >/dev/null; wait_for open menu >/dev/null
I key a; I key Right; I key a; I key Right; I key t; I key Return
check "chosen in the menu: it runs (field codes gone)" "$(wait_for started started)" started

# Wine removed: its entries are gone (the program they run is missing)
rm $T/bin/wine
reconfigure
check "wine not installed: no Wine menu" "$($H remote _menutree | grep -c '^  Wine/')" 0

# installed while running (in the user's directory): there the next time
mkdir -p $XDG_DATA_HOME/applications
entry $XDG_DATA_HOME/applications/newgame.desktop "New Game" "Game;" "newgame"
check "a program installed: in the menu" "$($H remote _menutree | grep -c '^    New Game$')" 1
rm $XDG_DATA_HOME/applications/newgame.desktop
check "and removed: gone" "$($H remote _menutree | grep -c '^    New Game$')" 0

# the scale: automatic without a setting; the Scale menu has Automatic
check "the scale without a setting: automatic (1, a headless output has no size)" \
    "$($H remote _outputs | head -1 | tr '\t' '\n' | grep '^scale=')" "scale=1"
check "the Scale menu: Automatic first" "$(echo "$tree" | sed -n '/^Scale\//{n;p}')" "  Automatic"
$H stop >/dev/null 2>&1

# started again: the files are there, nothing is written over
printf '[begin] (Mine)\n[exec] (Only) {true}\n[end]\n' > $HOME/.fluxbox/menu
rm $HOME/.fluxbox/keys
NORC=1 $H start >/dev/null 2>&1 || true
check "a missing file written again" "$(grep -c '^Mod1 Tab' $HOME/.fluxbox/keys)" 1
check "a changed file left alone" "$(head -1 $HOME/.fluxbox/menu)" "[begin] (Mine)"
check "and used" "$($H remote _menutree | tr '\n' '|')" "Only|"

# [applications] {inline}: the categories in the menu itself, between the
# entries around it; a program installed shows the next time it opens
printf '[begin] (Mine)\n[exec] (Top) {true}\n[applications] (Applications) {inline}\n[exit] (Exit)\n[end]\n' > $HOME/.fluxbox/menu
reconfigure
check "{inline}: the categories in the root menu" "$($H remote _menutree | grep '^[^ ]' | tr '\n' '|')" \
    "Top|Development/|Accessories/|Other/|Exit|"
mkdir -p $XDG_DATA_HOME/applications
entry $XDG_DATA_HOME/applications/newgame.desktop "New Game" "Game;" "newgame"
check "{inline}: a program installed, its category comes" "$($H remote _menutree | grep '^[^ ]' | tr '\n' '|')" \
    "Top|Development/|Games/|Accessories/|Other/|Exit|"
$H remote RootMenu >/dev/null
check "{inline}: the menu opens (built again)" "$(wait_for open menu)" open
I key Escape; wait_for closed menu >/dev/null
rm $XDG_DATA_HOME/applications/newgame.desktop
$H stop >/dev/null 2>&1

# with -rc (another configuration): nothing written to ~/.fluxbox
rm -rf $HOME/.fluxbox
mkdir -p $T/other && : > $T/other/init
FBWL_ARGS="-rc $T/other/init" $H start >/dev/null 2>&1 || true
check "with -rc: no ~/.fluxbox" "$([ -e $HOME/.fluxbox ] && echo made || echo none)" none
$H stop >/dev/null 2>&1

[ $fail = 0 ] && echo "all new user tests passed"
exit $fail
