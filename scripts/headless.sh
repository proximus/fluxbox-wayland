#!/bin/sh
# headless.sh - run fluxbox-wayland on a virtual output for testing over ssh.
#
#   scripts/headless.sh start      start the compositor (on a copy of ~/.fluxbox)
#   scripts/headless.sh run CMD    run a client inside it
#   scripts/headless.sh shot FILE  take a screenshot with grim
#   scripts/headless.sh remote CMD send a fluxbox command
#   scripts/headless.sh pid        the compositor's process id
#   scripts/headless.sh running    "running" while it runs, else "ended"
#   scripts/headless.sh stop       stop it, and wait until it has ended
#
# FBWL_RUN=DIR: its files (state, log, the copy of ~/.fluxbox, the
# clients' log) are there, default /tmp; each test of scripts/ci.sh -j N
# has its own, so tests run side by side, each with its own compositor.
set -e
cd "$(dirname "$0")/.."
. scripts/devenv.sh
export XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-/run/user/$(id -u)}
export FBWL_STYLES_DIR=$PWD/data/styles
# no core dumps from test runs (XWayland runs with -core and would write one
# into the source tree when it cannot start)
ulimit -c 0
RUN=${FBWL_RUN:-/tmp}
STATE=$RUN/fbwl-headless.env
LOG=$RUN/fbwl-headless.log
PIDFILE=$RUN/fbwl-headless.pid

# the compositor of this FBWL_RUN (not another one's), while it is there:
# not a zombie (one whose parent has not reaped it yet has ended)
compositor() {
    [ -s "$PIDFILE" ] || return 1
    _p=$(cat "$PIDFILE")
    case "$(ps -o stat= -p "$_p" 2>/dev/null)" in ""|Z*) return 1 ;; esac
    echo "$_p"
}

# stop it and wait until it has ended (its log is complete then), at most 5 s
stop_compositor() {
    _p=$(compositor) || return 0
    kill "$_p" 2>/dev/null || true
    for i in $(seq 1 250); do
        compositor >/dev/null || return 0
        sleep 0.02
    done
}

case "$1" in
start)
    # the compositor before ends first (its log is complete then)
    stop_compositor
    # FBWL_KEEP_LOGS=DIR (the CI): the log of the compositor before is kept
    # there (a test may start several), else only the last one is left
    if [ -n "${FBWL_KEEP_LOGS:-}" ] && [ -s "$LOG" ]; then
        mkdir -p "$FBWL_KEEP_LOGS"
        n=$(ls "$FBWL_KEEP_LOGS" | wc -l)
        cp "$LOG" "$FBWL_KEEP_LOGS/compositor-$((n + 1)).log"
    fi
    : > "$LOG"
    # Tests never write to the real ~/.fluxbox: work on a fresh copy.
    # (SaveRC, SetStyle and wallpaper choices are written to the copy.)
    TESTCFG=$RUN/fbwl-test-config
    rm -rf "$TESTCFG" && mkdir -p "$TESTCFG"
    [ -d "$HOME/.fluxbox" ] && cp -r "$HOME/.fluxbox/." "$TESTCFG/"
    # the system tray only with TRAY=1 (on a private bus, tests/tray.sh): a
    # test compositor must not take the tray of the user's session
    [ "${TRAY:-0}" = 1 ] || export FBWL_TRAY=0
    # nor talk to the machine's logind (a sleep inhibitor on the host),
    # unless LOGIND=1
    [ "${LOGIND:-0}" = 1 ] || export FBWL_LOGIND=0
    # nor tell the user's media players what the media keys say, unless
    # MPRIS=1 (on a private bus, tests/mediakeys.sh)
    [ "${MPRIS:-0}" = 1 ] || export FBWL_MPRIS=0
    # RENDERER=config: no WLR_RENDERER, session.renderer from init-wayland decides
    if [ "${RENDERER:-pixman}" = config ]; then unset WLR_RENDERER; else export WLR_RENDERER=${RENDERER:-pixman}; fi
    # NORC=1: no -rc, as a login starts it: the ~/.fluxbox of $HOME
    # (tests/newuser.sh, with a home of its own)
    RC="-rc $TESTCFG/init"
    [ "${NORC:-0}" = 1 ] && RC=""
    WLR_BACKENDS=headless WLR_HEADLESS_OUTPUTS=${OUTPUTS:-1} \
    WLR_LIBINPUT_NO_DEVICES=1 FBWL_ALLOW_REMOTE=1 \
    WLR_XWAYLAND=${FBWL_ROOT:+$FBWL_ROOT/usr/bin/}Xwayland \
        setsid ./${BUILD:-build}/fluxbox-wayland -d $RC ${FBWL_ARGS} >"$LOG" 2>&1 </dev/null &
    # until it runs, at most 5 s; one that ended (it could not start) is
    # not waited for (setsid execs it: $! is the compositor)
    P=$!
    echo $P > "$PIDFILE"
    for i in $(seq 1 250); do
        d=$(sed -n 's/.*running on WAYLAND_DISPLAY=\([^ ]*\).*/\1/p' "$LOG" | head -1)
        [ -n "$d" ] && break
        case "$(ps -o stat= -p $P 2>/dev/null)" in ""|Z*) break ;; esac
        sleep 0.02
    done
    [ -n "$d" ] || { echo "compositor did not start"; tail -30 "$LOG"; exit 1; }
    x=$(sed -n 's/.*Xwayland.*on display \(:[0-9]*\).*/\1/p' "$LOG" | head -1)
    echo "WAYLAND_DISPLAY=$d" > "$STATE"
    echo "FLUXBOX_SOCKET=$XDG_RUNTIME_DIR/fluxbox-wayland.$d.sock" >> "$STATE"
    echo "started on $d"
    ;;
run)
    shift
    . "$STATE"; export WAYLAND_DISPLAY FLUXBOX_SOCKET
    DISPLAY=$(sed -n 's/.*X11 DISPLAY=\(:[0-9]*\).*/\1/p' "$LOG" | head -1)
    [ -n "$DISPLAY" ] && export DISPLAY
    setsid sh -c "$*" >>"$RUN/fbwl-clients.log" 2>&1 </dev/null &
    ;;
shot)
    . "$STATE"; export WAYLAND_DISPLAY
    grim "${2:-$RUN/fbwl.png}"
    ;;
remote)
    shift
    . "$STATE"; export WAYLAND_DISPLAY FLUXBOX_SOCKET
    ./${BUILD:-build}/fluxbox-remote-wayland "$@"
    ;;
pid)
    compositor
    ;;
running)
    compositor >/dev/null && echo running || echo ended
    ;;
stop)
    stop_compositor
    ;;
log)
    tail -${2:-40} "$LOG"
    ;;
esac
