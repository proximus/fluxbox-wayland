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

reloads() { scripts/headless.sh remote _reloads; }

reloaded() {
    _n=$(reloads)
    "$@"
    wait_for "$((_n + 1))" reloads >/dev/null
}

reconfigure() { reloaded scripts/headless.sh remote Reconfigure >/dev/null; }

virtual_keyboards() { scripts/headless.sh remote _input | grep -c '^keyboard.*virtual=1'; }
