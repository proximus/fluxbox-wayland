#!/bin/sh
# clipboard.sh - what was copied outlives the program it came from: the
# compositor keeps a copy (the text types and one image) and offers it once
# the program is gone; not a password (KeePassXC's hint), not above
# session.clipboard.maxSize, the primary selection only with
# session.clipboard.primary, nothing with session.clipboard.keep false.
# An X11 program's clipboard too, and X11 programs paste the kept copy
# (wlroots lets X11 programs at the clipboard only while an X11 window has
# the focus).
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
C() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/clip-client "$@"; }
state() { $H remote _clipboard | tr '\t' '\n' | sed -n "s/^$1=//p"; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
copied() { grep -q copied $FBWL_RUN/fbwl-clip.out 2>/dev/null; }
# the selection the program copied to: clipboard or primary
SLOT=clipboard
# copy in a program that stays (in the background) until it is killed: it
# has copied when the compositor has the selection (it waits for that), and
# the compositor has read its copy when it no longer says +reading
copy() {
    . $FBWL_RUN/fbwl-headless.env
    SLOT=clipboard; case " $* " in *" --primary "*) SLOT=primary ;; esac
    : > $FBWL_RUN/fbwl-clip.out
    WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/clip-client copy "$@" > $FBWL_RUN/fbwl-clip.out & CP=$!
    wait_until copied
    wait_for program state $SLOT >/dev/null
}
# the program quits: the compositor offers its copy (kept) or none
gone() { case "$(state $SLOT)" in program*) return 1 ;; esac; }
quit() { kill $CP 2>/dev/null; wait $CP 2>/dev/null; wait_until gone; }
CFG=$FBWL_RUN/fbwl-cliptest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\nsession.keyFile: %s/keys\n' $CFG $CFG > $CFG/init
: > $CFG/init-wayland
FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
# a keyboard for the whole test (a program gets the keyboard focus to copy)
. $FBWL_RUN/fbwl-headless.env
WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input wait 600000 >/dev/null 2>&1 & KB=$!
wait_for 1 virtual_keyboards >/dev/null

check "nothing copied yet" "$(C paste)" "(empty)"
copy "hello clipboard"
check "pasted while the program runs" "$(C paste)" "hello clipboard"
check "the program has it, a copy kept" "$(state clipboard) $(state clipboardTypes) $(state clipboardBytes)" \
    "program text/plain;charset=utf-8,text/plain 30"
quit
check "the program gone: the copy offered" "$(state clipboard)" kept
check "pasted after it quit" "$(C paste)" "hello clipboard"
check "with its types" "$(C types | tr '\n' ' ')" "text/plain;charset=utf-8 text/plain "
check "as each of them" "$(C paste --type text/plain)" "hello clipboard"

# a new copy replaces the kept one
copy "second"
check "a new copy: the program has it" "$(state clipboard)" program
quit
check "and it is kept after that" "$(C paste)" second

# an image: the text types and one image (png of those offered)
printf 'PNGDATA\001\002' > $CFG/img
copy --type text/html --type image/jpeg --type image/png --type application/x-moz-file --file $CFG/img
quit
check "an image: text and image/png kept" "$(C types | tr '\n' ' ')" "text/html image/png "
check "the image's bytes" "$(C paste --type image/png | od -An -c | tr -s ' ')" "$(od -An -c $CFG/img | tr -s ' ')"

# a password is not kept
copy --secret "hunter2"
check "a password: pasted while its program runs" "$(C paste)" hunter2
quit
check "a password: not kept" "$(C paste) $(state clipboardTypes)" "(empty) -"

# larger than session.clipboard.maxSize (MiB)
head -c 2097152 /dev/zero | tr '\0' x > $CFG/big
copy --file $CFG/big
quit
check "2 MiB kept (default 32 MiB)" "$(CLIP_BYTES=1 C paste 2>&1 >/dev/null)" "2097152 bytes"
printf 'session.clipboard.maxSize: 1\n' > $CFG/init-wayland
reconfigure
copy --file $CFG/big
quit
check "2 MiB with maxSize 1: not kept" "$(C paste)" "(empty)"

# the primary selection (middle click): only with session.clipboard.primary
: > $CFG/init-wayland
reconfigure
copy --primary "middle"
check "the primary selection while its program runs" "$(C paste --primary)" middle
quit
check "the primary selection: not kept by default" "$(C paste --primary)" "(empty)"
printf 'session.clipboard.primary: true\n' > $CFG/init-wayland
reconfigure
copy --primary "middle"
quit
check "session.clipboard.primary true: kept" "$(C paste --primary) $(state primary)" "middle kept"

# session.clipboard.keep false: nothing kept
printf 'session.clipboard.keep: false\n' > $CFG/init-wayland
reconfigure
copy "gone"
quit
check "session.clipboard.keep false: not kept" "$(C paste)" "(empty)"
: > $CFG/init-wayland
reconfigure

# X11: xclip's clipboard is kept after it quits, and X11 programs paste the copy
X=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' $FBWL_RUN/fbwl-headless.log | head -1)
if command -v xclip >/dev/null && [ -n "$X" ] &&
    DISPLAY=$X timeout 10 sh -c 'xdpyinfo >/dev/null 2>&1 || xwininfo -root >/dev/null 2>&1'; then
    # X11 programs may set the clipboard only while an X11 window has the focus
    x11_focused() { $H remote _windows | grep 'focused=1' | grep -c 'kind=x11'; }
    xpaste() { DISPLAY=$X timeout 5 xclip -selection clipboard -o 2>/dev/null; }
    DISPLAY=$X ./$B/tests/x11-icon 30 fbwl-clip >/dev/null 2>&1 & XW=$!
    wait_for 1 x11_focused >/dev/null
    printf 'from x11' | DISPLAY=$X xclip -quiet -selection clipboard -i >/dev/null 2>&1 & XC=$!
    # xclip has it: the compositor has read the copy
    wait_for program state clipboard >/dev/null
    check "X11: pasted while xclip runs" "$(C paste)" "from x11"
    kill $XC $XW 2>/dev/null; wait $XC $XW 2>/dev/null
    check "X11: kept after xclip quit" "$(wait_for kept state clipboard >/dev/null; C paste) $(state clipboard)" "from x11 kept"
    copy "to x11"
    quit
    # and read it only while an X11 window has the focus
    DISPLAY=$X ./$B/tests/x11-icon 30 fbwl-clip >/dev/null 2>&1 & XW=$!
    wait_for 1 x11_focused >/dev/null
    # the X11 side gets the clipboard when the X11 window has the focus
    check "an X11 program pastes the kept copy" "$(wait_for "to x11" xpaste)" "to x11"
    kill $XW 2>/dev/null; wait $XW 2>/dev/null
else
    echo "skip X11 (no xclip or XWayland)"
fi

kill $KB 2>/dev/null
stopped
check "a clean exit with a kept copy" "$(grep -c -E 'Assertion|Segmentation|AddressSanitizer' $FBWL_RUN/fbwl-headless.log)" 0
[ $fail -eq 0 ] && echo "all clipboard tests passed"
exit $fail
