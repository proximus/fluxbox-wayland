# tests/lib/pulse.sh - a sound server of the test's own, sourced by tests:
# a PulseAudio daemon with the outputs Speakers and Headphones (null
# sinks, Speakers the default) and the input Microphone (a null source),
# PULSE_SERVER set for the compositor and pactl.
#
#   pa_start DIR          start it (its socket and log in DIR)
#   pa_stop               end it
#   pa_level [SINK]       a sink's volume in percent (default: the default)
#   pa_muted [SINK]       yes / no
#   pa_source_muted SRC   yes / no
#   pa_stream_level IDX   a stream's (sink input's) volume in percent
#   pa_stream_sink IDX    the name of the sink it plays on

pa_start() {
    PA_DIR=$1
    rm -rf "$PA_DIR"; mkdir -p "$PA_DIR"
    HOME=$PA_DIR PULSE_RUNTIME_PATH=$PA_DIR pulseaudio -n --daemonize=no --exit-idle-time=-1 \
        --use-pid-file=no --disallow-exit \
        -L "module-native-protocol-unix auth-anonymous=1 socket=$PA_DIR/native" \
        -L "module-null-sink sink_name=speakers sink_properties=device.description=Speakers" \
        -L "module-null-sink sink_name=headphones sink_properties=device.description=Headphones" \
        -L "module-null-source source_name=mic description=Microphone" \
        >"$PA_DIR/pa.log" 2>&1 &
    PA_PID=$!
    export PULSE_SERVER=unix:$PA_DIR/native
    i=0
    while ! LC_ALL=C pactl info >/dev/null 2>&1 && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
    LC_ALL=C pactl set-default-sink speakers
    LC_ALL=C pactl set-default-source mic
}

pa_stop() {
    [ -n "${PA_PID:-}" ] && kill "$PA_PID" 2>/dev/null && wait "$PA_PID" 2>/dev/null
    PA_PID=
}

pa_level() { LC_ALL=C pactl get-sink-volume "${1:-@DEFAULT_SINK@}" | grep -o '[0-9]*%' | head -1 | tr -d %; }
pa_muted() { LC_ALL=C pactl get-sink-mute "${1:-@DEFAULT_SINK@}" | sed 's/^Mute: //'; }
pa_source_muted() { LC_ALL=C pactl get-source-mute "$1" | sed 's/^Mute: //'; }
pa_stream_level() {
    LC_ALL=C pactl list sink-inputs | awk -v n="#$1" '$1 == "Sink" && $2 == "Input" { f = ($3 == n) } f && /Volume:/ { print; exit }' |
        grep -o '[0-9]*%' | head -1 | tr -d %
}
pa_stream_sink() {
    s=$(LC_ALL=C pactl list short sink-inputs | awk -v n="$1" '$1 == n { print $2 }')
    LC_ALL=C pactl list short sinks | awk -v n="$s" '$1 == n { print $2 }'
}
