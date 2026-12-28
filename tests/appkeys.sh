#!/bin/sh
# appkeys.sh - the program keys out of the box (#61): XF86WWW, XF86Mail,
# XF86Explorer, XF86Calculator, unbound, run OpenDefault: the user's
# default program (mimeapps.list, the user's first), else one that says
# it handles it (MimeType=), the calculator by Categories=Calculator;
# Print runs Screenshot (here a fake flameshot). With programs of its own
# (XDG directories of the test).
cd "$(dirname "$0")/.."
H=scripts/headless.sh
B=${BUILD:-build}
I() { . /tmp/fbwl-headless.env; WAYLAND_DISPLAY=$WAYLAND_DISPLAY ./$B/tests/fbwl-input "$@"; }
LOG=/tmp/fbwl-headless.log
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
CFG=/tmp/fbwl-appkeystest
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
printf 'Mod1 F2 :Exec true\n' > $CFG/keys
printf 'session.keyFile: %s/keys\n' $CFG > $CFG/init
PATH=$CFG/bin:$PATH XDG_CONFIG_HOME=$CFG/config XDG_DATA_HOME=$CFG/data XDG_DATA_DIRS=$CFG/sys \
    FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1; sleep 0.5

I key XF86WWW; sleep 0.5
check "the browser key: the user's default (not one that only says it can)" "$(ran)" fbwl-mybrowser
rm -f $CFG/ran/*
I key XF86Mail; sleep 0.5
check "the mail key: the default for mailto" "$(ran)" fbwl-mail
rm -f $CFG/ran/*
I key XF86Explorer; sleep 0.5
check "the file manager key: no default, the one for folders" "$(ran)" fbwl-files
rm -f $CFG/ran/*
I key Super+e; sleep 0.5
check "Super+E (a keyboard's file manager key sends it): the file manager" "$(ran)" fbwl-files
rm -f $CFG/ran/*
I key XF86Calculator; sleep 0.5
check "the calculator key: Categories=Calculator" "$(ran)" fbwl-calc
rm -f $CFG/ran/*
I key Print; sleep 0.5
check "Print: a screenshot (flameshot gui)" "$(cat $CFG/ran/flameshot 2>/dev/null)" gui
rm $CFG/data/applications/fbwl-calc.desktop; sleep 0.2
I key XF86Calculator; sleep 0.5
check "no calculator installed: said" "$(grep -c 'OpenDefault calculator: no program for it is installed' $LOG)" 1
$H stop
exit $fail
