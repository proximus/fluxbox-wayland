# tests/lib/fbwl.sh - waiting for the compositor, sourced by tests after
# tests/lib/wait.sh:
#
#   reloaded CMD...    runs CMD, which makes the compositor read things again
#                      (Reconfigure, Restart, SetStyle, SIGUSR1/USR2/HUP),
#                      and waits until that is done: it is done after the
#                      command returns, in an idle callback; _reloads counts
#                      it when it is
#   reconfigure        Reconfigure, and wait until it is done
#   virtual_keyboards  how many virtual keyboards there are (_input)
#   focused_title      the title of the focused window
#   configuring        how many tabs of all windows have not answered every
#                      size they were sent (_windows configuring=)
#   drawn              waits until none has: every window has drawn at its
#                      size, its frame has that size
#   stopped            stops the compositor and waits until it has ended

reloads() { scripts/headless.sh remote _reloads; }

reloaded() {
    _n=$(reloads)
    "$@"
    wait_for "$((_n + 1))" reloads >/dev/null
}

reconfigure() { reloaded scripts/headless.sh remote Reconfigure >/dev/null; }

virtual_keyboards() { scripts/headless.sh remote _input | grep -c '^keyboard.*virtual=1'; }

focused_title() {
    scripts/headless.sh remote _windows |
        awk -F'\t' '$3=="focused=1" { for (i=1;i<=NF;i++) if (index($i,"title=")==1) print substr($i,7) }'
}

configuring() {
    scripts/headless.sh remote _windows | tr '\t' '\n' | sed -n 's/^configuring=//p' |
        awk '{ n += $1 } END { print n + 0 }'
}

drawn() { wait_for 0 configuring >/dev/null; }

compositor_running() { pgrep -f '/fluxbox-wayland -d' >/dev/null && echo running || echo ended; }

stopped() {
    scripts/headless.sh stop >/dev/null 2>&1
    wait_for ended compositor_running >/dev/null
}
