#!/bin/sh
# appkeys.sh - the program keys out of the box (#61): XF86WWW, XF86Mail,
# XF86Explorer, XF86Calculator, unbound, run OpenDefault: the user's
# default program (mimeapps.list, the user's first), else one that says
# it handles it (MimeType=), the calculator by Categories=Calculator;
# Print runs Screenshot (here a fake flameshot). With programs of its own
# (XDG directories of the test).
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
B=${BUILD:-build}
I() { . $FBWL_RUN/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
LOG=$FBWL_RUN/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
CFG=$FBWL_RUN/fbwl-appkeystest
rm -rf $CFG; mkdir -p $CFG/bin $CFG/config $CFG/data/applications $CFG/sys $CFG/ran
entry() { # id, name, extra lines
    printf '[Desktop Entry]\nType=Application\nName=%s\nExec=touch %s/ran/%s\n%s\n' "$2" $CFG "$1" "$3" \
        > $CFG/data/applications/$1.desktop
}
entry fbwl-browser "Browser" "MimeType=x-scheme-handler/https;text/html;"
entry fbwl-mybrowser "My browser" ""
entry fbwl-mail "Mail" ""
entry fbwl-files "Files" "MimeType=inode/directory;"
entry fbwl-calc "Calculator" "Categories=Utility;Calculator;"
printf '[Default Applications]\nx-scheme-handler/https=fbwl-mybrowser.desktop\nx-scheme-handler/mailto=fbwl-mail.desktop\n' \
    > $CFG/config/mimeapps.list
printf '#!/bin/sh\necho "$*" >> %s/ran/flameshot\n' $CFG > $CFG/bin/flameshot
chmod +x $CFG/bin/flameshot
ran() { ls $CFG/ran | tr '\n' ' ' | sed 's/ $//'; }
. tests/lib/wait.sh
# what the keys started: a program is started when the key is done, it
# runs a moment later
shot() { cat $CFG/ran/flameshot 2>/dev/null; }
logged() { grep -c "$1" $LOG; }
printf 'Mod1 F2 :Exec true\n' > $CFG/keys
printf 'session.keyFile: %s/keys\n' $CFG > $CFG/init
PATH=$CFG/bin:$PATH XDG_CONFIG_HOME=$CFG/config XDG_DATA_HOME=$CFG/data XDG_DATA_DIRS=$CFG/sys \
    FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1

I key XF86WWW
check "the browser key: the user's default (not one that only says it can)" "$(wait_for fbwl-mybrowser ran)" fbwl-mybrowser
rm -f $CFG/ran/*
I key XF86Mail
check "the mail key: the default for mailto" "$(wait_for fbwl-mail ran)" fbwl-mail
rm -f $CFG/ran/*
I key XF86Explorer
check "the file manager key: no default, the one for folders" "$(wait_for fbwl-files ran)" fbwl-files
rm -f $CFG/ran/*
I key Super+e
check "Super+E (a keyboard's file manager key sends it): the file manager" "$(wait_for fbwl-files ran)" fbwl-files
rm -f $CFG/ran/*
I key XF86Calculator
check "the calculator key: Categories=Calculator" "$(wait_for fbwl-calc ran)" fbwl-calc
rm -f $CFG/ran/*
I key Print
check "Print: a screenshot (flameshot gui)" "$(wait_for gui shot)" gui
# the programs are read again when their folders changed (their times)
rm $CFG/data/applications/fbwl-calc.desktop
I key XF86Calculator
check "no calculator installed: said" "$(wait_for 1 logged 'OpenDefault calculator: no program for it is installed')" 1
$H stop
exit $fail
