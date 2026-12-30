# tests/lib/fbwl.sh - waiting for the compositor, sourced by tests after
# tests/lib/wait.sh:
#
#   reconfigure        Reconfigure, and wait until it is done (it is done
#                      after the command returns, in an idle callback:
#                      _reloads counts it)
#   virtual_keyboards  how many virtual keyboards there are (_input)

reconfigure() {
    _n=$(scripts/headless.sh remote _reloads)
    scripts/headless.sh remote Reconfigure >/dev/null
    wait_for "$((_n + 1))" scripts/headless.sh remote _reloads >/dev/null
}

virtual_keyboards() { scripts/headless.sh remote _input | grep -c '^keyboard.*virtual=1'; }
