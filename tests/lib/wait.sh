# tests/lib/wait.sh - waiting for a condition instead of a fixed sleep,
# sourced by tests:
#
#   wait_for WANT CMD [ARGS...]
#
# runs CMD (a command or a shell function) until what it prints is WANT,
# every 20 ms, at most WAIT_FOR seconds (default 5); prints what it printed
# last, so a check reads as before:
#
#   check "the raise volume key: +5%" "$(wait_for 50 pa_level speakers)" 50
#
# It is as fast as the compositor (usually some milliseconds), and on a
# slow machine waits longer before a check fails.
#
#   wait_until CMD [ARGS...]    the same, until CMD succeeds (exit 0)

wait_for() {
    _want=$1
    shift
    _end=$(( $(date +%s%N) / 1000000 + ${WAIT_FOR:-5} * 1000 ))
    while :; do
        _got=$("$@" 2>/dev/null)
        if [ "$_got" = "$_want" ] || [ $(( $(date +%s%N) / 1000000 )) -ge $_end ]; then
            printf '%s\n' "$_got"
            return 0
        fi
        sleep 0.02
    done
}

wait_until() {
    _end=$(( $(date +%s%N) / 1000000 + ${WAIT_FOR:-5} * 1000 ))
    while ! "$@" >/dev/null 2>&1; do
        [ $(( $(date +%s%N) / 1000000 )) -ge $_end ] && return 1
        sleep 0.02
    done
    return 0
}
