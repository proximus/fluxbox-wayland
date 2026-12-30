#!/bin/sh
# outputconfig.sh - each monitor's own settings (#13) in init-wayland:
# session.screen0.output.<name>.scale, position, transform, adaptiveSync,
# mode; applied at the start, on Reconfigure when they changed and when a
# monitor is plugged in; what wlr-randr changes is saved there (the rest of
# the file kept) and stays on Reconfigure.
cd "$(dirname "$0")/.."
# its own files under FBWL_RUN (scripts/ci.sh -j N: each test its own)
export FBWL_RUN=${FBWL_RUN:-/tmp}
H=scripts/headless.sh
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1 (got '$2', want '$3')"; fail=1; fi; }
# a field of an output's _outputs line; "geom" is the second column
of() { $H remote _outputs | awk -F'\t' -v n="$1" -v f="$2" '$1==n { if (f=="geom") print $2; else for (i=3;i<=NF;i++) if (index($i,f"=")==1) print substr($i,length(f)+2) }'; }
setting() { sed -n "s/^session.screen0.output.$1.$2:[[:space:]]*//p" $CFG/init-wayland; }
. tests/lib/wait.sh
. tests/lib/fbwl.sh
# the monitors there (each is set up when it comes)
outputs() { $H remote _outputs | grep -c '^HEADLESS-'; }
CFG=$FBWL_RUN/fbwl-outputconfigtest
rm -rf $CFG; mkdir -p $CFG
printf '[begin] (Test)\n[end]\n' > $CFG/menu
printf 'session.menuFile: %s/menu\n' $CFG > $CFG/init
cat > $CFG/init-wayland <<'IW'
! my outputs
session.screen0.output.HEADLESS-1.scale:	1.5
session.screen0.output.HEADLESS-2.position:	2000,0
session.screen0.output.HEADLESS-2.transform:	90
IW
OUTPUTS=2 FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
wait_for 2 outputs >/dev/null
check "HEADLESS-1: its own scale 1.5" "$(of HEADLESS-1 scale)" 1.5
check "HEADLESS-2: the global scale (1)" "$(of HEADLESS-2 scale)" 1
check "HEADLESS-2: at 2000,0, turned (720 wide, 1280 high)" "$(of HEADLESS-2 geom)" "2000,0,720x1280"
check "and its transform" "$(of HEADLESS-2 transform)" 90

# changed in the file, Reconfigure: applied
sed -i 's/^\(session.screen0.output.HEADLESS-2.transform:\).*/\1\tnormal/' $CFG/init-wayland
printf 'session.screen0.output.HEADLESS-1.mode:\t1024x768\n' >> $CFG/init-wayland
reconfigure
check "transform normal again" "$(of HEADLESS-2 geom)" "2000,0,1280x720"
check "HEADLESS-1: the mode 1024x768 at scale 1.5 (rounded down)" "$(of HEADLESS-1 geom | cut -d, -f3)" "682x512"
sed -i '/HEADLESS-2.position/d' $CFG/init-wayland
reconfigure
# without a position wlroots places it beside the others (in the layout's order)
check "no position: side by side, not overlapping" "$($H remote _outputs | awk -F'\t' '$1 ~ /^HEADLESS-[12]$/ { split($2, g, "[,x]"); print g[1], g[1] + g[3] }' | sort -n | awk 'NR==1 { a=$1; e=$2 } NR==2 { print (a == 0 && $1 == e) ? "yes" : "no" }')" yes
check "the file: the comment kept" "$(head -1 $CFG/init-wayland)" "! my outputs"

# wlr-randr: applied and saved in init-wayland, Reconfigure keeps it
if command -v wlr-randr >/dev/null 2>&1; then
    . $FBWL_RUN/fbwl-headless.env
    WAYLAND_DISPLAY=$WAYLAND_DISPLAY wlr-randr --output HEADLESS-2 --scale 2 --transform 180 --pos 3000,100 >/dev/null 2>&1
    randr() { echo "$(of HEADLESS-2 scale) $(of HEADLESS-2 transform) $(of HEADLESS-2 geom | cut -d, -f1,2)"; }
    check "wlr-randr: scale 2, transform 180, at 3000,100" "$(wait_for "2 180 3000,100" randr)" "2 180 3000,100"
    check "saved: scale" "$(setting HEADLESS-2 scale)" 2
    check "saved: transform" "$(setting HEADLESS-2 transform)" 180
    check "saved: position" "$(setting HEADLESS-2 position)" "3000,100"
    check "the rest of the file kept" "$(head -2 $CFG/init-wayland | tr '\n' '|')" "! my outputs|session.screen0.output.HEADLESS-1.scale:	1.5|"
    reconfigure
    check "Reconfigure: as wlr-randr set it" "$(of HEADLESS-2 scale) $(of HEADLESS-2 transform) $(of HEADLESS-2 geom | cut -d, -f1,2)" "2 180 3000,100"
else
    echo "skip wlr-randr (not installed)"
fi

# a monitor plugged in: its settings
printf 'session.screen0.output.HEADLESS-3.transform:\t270\nsession.screen0.output.HEADLESS-3.scale:\t2\n' >> $CFG/init-wayland
reconfigure
$H remote "_headless add 800x600" >/dev/null
plugged() { echo "$(of HEADLESS-3 transform) $(of HEADLESS-3 scale) $(of HEADLESS-3 geom | cut -d, -f3)"; }
check "plugged in: its transform and scale" "$(wait_for "270 2 300x400" plugged)" "270 2 300x400"

$H stop >/dev/null 2>&1

# the monitor's own name (model and serial; FBWL_TEST_OUTPUT_MODEL gives the
# headless ones one): its settings win over the port's, wlr-randr saves there
cat > $CFG/init-wayland <<'IW'
session.screen0.output.HEADLESS-2.transform:	180
session.screen0.output.Test_Monitor_HEADLESS-2.transform:	90
IW
FBWL_TEST_OUTPUT_MODEL="Test Monitor" OUTPUTS=2 FBWL_ARGS="-rc $CFG/init" $H start >/dev/null 2>&1 || true
wait_for 2 outputs >/dev/null
check "_outputs tells the monitor's name (spaces as _)" "$(of HEADLESS-2 monitor)" "Test_Monitor_HEADLESS-2"
check "its own setting wins over the port's" "$(of HEADLESS-2 transform)" 90
sed -i '/Test_Monitor/d' $CFG/init-wayland
reconfigure
check "without it: the port's" "$(of HEADLESS-2 transform)" 180
printf 'session.screen0.output.Test_Monitor_HEADLESS-2.scale:\t1.5\n' >> $CFG/init-wayland
reconfigure
check "its own scale" "$(of HEADLESS-2 scale)" 1.5
# the monitor on this port wins over the monitor anywhere (HDMI and DP differ)
printf 'session.screen0.output.Test_Monitor_HEADLESS-2@HEADLESS-2.scale:\t2\n' >> $CFG/init-wayland
reconfigure
check "the monitor on this port: its scale wins" "$(of HEADLESS-2 scale)" 2
if command -v wlr-randr >/dev/null 2>&1; then
    . $FBWL_RUN/fbwl-headless.env
    WAYLAND_DISPLAY=$WAYLAND_DISPLAY wlr-randr --output HEADLESS-2 --transform 270 >/dev/null 2>&1
    saved() { sed -n 's/^session.screen0.output.Test_Monitor_HEADLESS-2@HEADLESS-2.transform:[[:space:]]*//p' $CFG/init-wayland; }
    check "wlr-randr: saved under the most specific name with settings (monitor@port)" "$(wait_for 270 saved)" 270
fi
$H stop >/dev/null 2>&1
[ $fail = 0 ] && echo "all output configuration tests passed"
exit $fail
