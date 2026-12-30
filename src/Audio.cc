// Audio.cc - the sound through libpulse in the compositor's main loop.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Audio.hh"

#include "LevelOsd.hh"
#include "PulseLoop.hh"
#include "Server.hh"
#include "VolumeSlider.hh"

#include <pulse/context.h>
#include <pulse/error.h>
#include <pulse/introspect.h>
#include <pulse/subscribe.h>
#include <pulse/volume.h>

#include <algorithm>

namespace fbwl {

namespace {

Audio *self(void *p) { return static_cast<Audio *>(p); }

// the loudest channel, as pavucontrol shows it
int percentOf(const pa_cvolume &v) { return volumePercent(pa_cvolume_max(&v)); }

std::vector<uint32_t> channelsOf(const pa_cvolume &v) { return std::vector<uint32_t>(v.values, v.values + v.channels); }

// the channels scaled to `percent` (their balance kept; all the same when
// they were all 0)
pa_cvolume scaled(const std::vector<uint32_t> &channels, int percent) {
    pa_cvolume cv;
    pa_cvolume_init(&cv);
    cv.channels = static_cast<uint8_t>(std::clamp<size_t>(channels.size(), 1, PA_CHANNELS_MAX));
    for (unsigned i = 0; i < cv.channels; ++i)
        cv.values[i] = i < channels.size() ? channels[i] : 0;
    pa_cvolume_scale(&cv, volumeFromPercent(std::clamp(percent, 0, 100)));
    return cv;
}

void unref(pa_operation *o) {
    if (o)
        pa_operation_unref(o);
}

} // namespace

Audio::Audio(Server &s) : m_server(s), m_loop(std::make_unique<PulseLoop>(s.loop)) {}

Audio::~Audio() {
    if (m_retryTimer)
        wl_event_source_remove(m_retryTimer);
    if (m_dropIdle)
        wl_event_source_remove(m_dropIdle);
    disconnect();
    m_loop.reset(); // after the context
}

void Audio::follow() {
    if (m_following)
        return;
    m_following = true;
    connect();
}

void Audio::connect() {
    m_ctx = pa_context_new(m_loop->api(), "fluxbox-wayland");
    if (!m_ctx)
        return;
    pa_context_set_state_callback(m_ctx, [](pa_context *, void *p) { self(p)->onState(); }, this);
    pa_context_set_subscribe_callback(
        m_ctx, [](pa_context *, pa_subscription_event_type_t t, uint32_t idx, void *p) { self(p)->onEvent(t, idx); },
        this);
    // NOFAIL: without a server it waits for one (it comes later at login)
    if (pa_context_connect(m_ctx, nullptr, static_cast<pa_context_flags_t>(PA_CONTEXT_NOAUTOSPAWN | PA_CONTEXT_NOFAIL),
                           nullptr) < 0) {
        // tried again every second until there is one: said once
        if (!m_saidNoConnect)
            wlr_log(WLR_INFO, "volume: waiting for the sound server (%s)", pa_strerror(pa_context_errno(m_ctx)));
        m_saidNoConnect = true;
        disconnect();
        connectSoon();
    }
}

void Audio::disconnect() {
    bool knew = m_output.has_value() || m_inputMuted.has_value();
    if (m_ctx) {
        pa_context_set_state_callback(m_ctx, nullptr, nullptr);
        pa_context_set_subscribe_callback(m_ctx, nullptr, nullptr);
        pa_context_disconnect(m_ctx);
        pa_context_unref(m_ctx);
        m_ctx = nullptr;
    }
    m_ready = false;
    m_haveServer = m_haveSinks = m_haveSources = m_haveStreams = false;
    m_pending = 0;
    m_setup = {};
    m_sinkChannels.clear();
    m_sourceChannels.clear();
    m_streamChannels.clear();
    m_output.reset();
    m_inputMuted.reset();
    if (knew && changed)
        changed();
}

void Audio::connectSoon() {
    if (!m_retryTimer)
        m_retryTimer = wl_event_loop_add_timer(m_server.loop, [](void *p) {
            self(p)->connect();
            return 0;
        }, this);
    wl_event_source_timer_update(m_retryTimer, 1000);
}

void Audio::onState() {
    switch (pa_context_get_state(m_ctx)) {
    case PA_CONTEXT_READY:
        m_ready = true;
        m_saidNoServer = m_saidNoConnect = false;
        wlr_log(WLR_INFO, "volume: connected to %s", pa_context_get_server(m_ctx) ? pa_context_get_server(m_ctx) : "the sound server");
        unref(pa_context_subscribe(m_ctx,
                                   static_cast<pa_subscription_mask_t>(PA_SUBSCRIPTION_MASK_SINK | PA_SUBSCRIPTION_MASK_SOURCE |
                                                                       PA_SUBSCRIPTION_MASK_SINK_INPUT |
                                                                       PA_SUBSCRIPTION_MASK_SERVER),
                                   nullptr, nullptr));
        readAll();
        break;
    case PA_CONTEXT_FAILED:
    case PA_CONTEXT_TERMINATED:
        // the server went away (PipeWire restarted): again in a moment
        wlr_log(WLR_INFO, "volume: the sound server went away");
        // not here: we are inside the context's callback
        if (!m_dropIdle)
            m_dropIdle = wl_event_loop_add_idle(m_server.loop, [](void *p) {
                self(p)->m_dropIdle = nullptr;
                self(p)->disconnect();
                self(p)->connectSoon();
            }, this);
        break;
    default:
        break;
    }
}

void Audio::readAll() {
    unref(pa_context_get_server_info(m_ctx, [](pa_context *, const pa_server_info *i, void *p) {
        self(p)->storeServer(i);
        self(p)->m_haveServer = true;
        self(p)->update();
    }, this));
    unref(pa_context_get_sink_info_list(m_ctx, [](pa_context *, const pa_sink_info *i, int eol, void *p) {
        if (eol < 0)
            return;
        if (eol > 0) {
            self(p)->m_haveSinks = true;
            self(p)->update();
        } else {
            self(p)->storeSink(i);
        }
    }, this));
    unref(pa_context_get_source_info_list(m_ctx, [](pa_context *, const pa_source_info *i, int eol, void *p) {
        if (eol < 0)
            return;
        if (eol > 0) {
            self(p)->m_haveSources = true;
            self(p)->update();
        } else {
            self(p)->storeSource(i);
        }
    }, this));
    unref(pa_context_get_sink_input_info_list(m_ctx, [](pa_context *, const pa_sink_input_info *i, int eol, void *p) {
        if (eol < 0)
            return;
        if (eol > 0) {
            self(p)->m_haveStreams = true;
            self(p)->update();
        } else {
            self(p)->storeStream(i);
        }
    }, this));
}

// a change on the server: that one object read again (or forgotten)
void Audio::onEvent(unsigned type, uint32_t index) {
    unsigned facility = type & PA_SUBSCRIPTION_EVENT_FACILITY_MASK;
    bool removed = (type & PA_SUBSCRIPTION_EVENT_TYPE_MASK) == PA_SUBSCRIPTION_EVENT_REMOVE;
    auto erase = [index](auto &list) {
        list.erase(std::remove_if(list.begin(), list.end(), [index](const auto &x) { return x.index == index; }),
                   list.end());
    };
    switch (facility) {
    case PA_SUBSCRIPTION_EVENT_SERVER:
        unref(pa_context_get_server_info(m_ctx, [](pa_context *, const pa_server_info *i, void *p) {
            self(p)->storeServer(i);
            self(p)->update();
        }, this));
        break;
    case PA_SUBSCRIPTION_EVENT_SINK:
        if (removed) {
            erase(m_setup.sinks);
            m_sinkChannels.erase(index);
            update();
        } else {
            unref(pa_context_get_sink_info_by_index(m_ctx, index, [](pa_context *, const pa_sink_info *i, int eol, void *p) {
                if (eol == 0)
                    self(p)->storeSink(i);
                else if (eol > 0)
                    self(p)->update();
            }, this));
        }
        break;
    case PA_SUBSCRIPTION_EVENT_SOURCE:
        if (removed) {
            erase(m_setup.sources);
            m_sourceChannels.erase(index);
            update();
        } else {
            unref(pa_context_get_source_info_by_index(m_ctx, index, [](pa_context *, const pa_source_info *i, int eol, void *p) {
                if (eol == 0)
                    self(p)->storeSource(i);
                else if (eol > 0)
                    self(p)->update();
            }, this));
        }
        break;
    case PA_SUBSCRIPTION_EVENT_SINK_INPUT:
        if (removed) {
            erase(m_setup.streams);
            m_streamChannels.erase(index);
            update();
        } else {
            unref(pa_context_get_sink_input_info(m_ctx, index, [](pa_context *, const pa_sink_input_info *i, int eol, void *p) {
                if (eol == 0)
                    self(p)->storeStream(i);
                else if (eol > 0)
                    self(p)->update();
            }, this));
        }
        break;
    default:
        break;
    }
}

void Audio::storeServer(const pa_server_info *i) {
    if (!i)
        return;
    m_setup.defaultSink = i->default_sink_name ? i->default_sink_name : "";
    m_setup.defaultSource = i->default_source_name ? i->default_source_name : "";
}

template <typename T> static T &upsert(std::vector<T> &list, uint32_t index) {
    for (T &x : list)
        if (x.index == index)
            return x;
    list.push_back({});
    list.back().index = index;
    return list.back();
}

void Audio::storeSink(const pa_sink_info *i) {
    AudioDevice &d = upsert(m_setup.sinks, i->index);
    d.name = i->name ? i->name : "";
    d.description = i->description && *i->description ? i->description : d.name;
    d.percent = percentOf(i->volume);
    d.muted = i->mute != 0;
    m_sinkChannels[i->index] = channelsOf(i->volume);
}

void Audio::storeSource(const pa_source_info *i) {
    // a source that listens to an output is no microphone
    if (i->monitor_of_sink != PA_INVALID_INDEX)
        return;
    AudioDevice &d = upsert(m_setup.sources, i->index);
    d.name = i->name ? i->name : "";
    d.description = i->description && *i->description ? i->description : d.name;
    d.percent = percentOf(i->volume);
    d.muted = i->mute != 0;
    m_sourceChannels[i->index] = channelsOf(i->volume);
}

void Audio::storeStream(const pa_sink_input_info *i) {
    AudioStream &s = upsert(m_setup.streams, i->index);
    s.sink = i->sink;
    const char *app = i->proplist ? pa_proplist_gets(i->proplist, PA_PROP_APPLICATION_NAME) : nullptr;
    const char *media = i->proplist ? pa_proplist_gets(i->proplist, PA_PROP_MEDIA_NAME) : nullptr;
    s.media = media ? media : "";
    s.app = app && *app ? app : !s.media.empty() ? s.media : "Stream " + std::to_string(i->index);
    s.percent = i->has_volume ? percentOf(i->volume) : 100;
    s.muted = i->mute != 0;
    m_streamChannels[i->index] = channelsOf(i->volume);
}

AudioDevice *Audio::defaultDevice(bool input) {
    auto &list = input ? m_setup.sources : m_setup.sinks;
    const std::string &name = input ? m_setup.defaultSource : m_setup.defaultSink;
    for (AudioDevice &d : list)
        if (d.name == name)
            return &d;
    return nullptr;
}

void Audio::update() {
    AudioDevice *out = defaultDevice(false), *in = defaultDevice(true);
    m_output = out ? std::optional<AudioLevel>(AudioLevel{out->percent, out->muted}) : std::nullopt;
    m_inputMuted = in ? std::optional<bool>(in->muted) : std::nullopt;
    if (changed)
        changed();
}

const AudioStream *Audio::stream(uint32_t index) const {
    for (const AudioStream &s : m_setup.streams)
        if (s.index == index)
            return &s;
    return nullptr;
}

AudioStream *Audio::streamMut(uint32_t index) {
    for (AudioStream &s : m_setup.streams)
        if (s.index == index)
            return &s;
    return nullptr;
}

bool Audio::usable() {
    follow();
    if (m_ready)
        return true;
    if (!m_saidNoServer) {
        m_saidNoServer = true;
        wlr_log(WLR_ERROR, "volume: no sound server (PipeWire's pipewire-pulse or PulseAudio) to talk to");
    }
    return false;
}

void Audio::sent() { ++m_pending; }

void Audio::opDone(pa_context *, int success, void *p) {
    Audio *a = self(p);
    if (a->m_pending > 0)
        --a->m_pending;
    if (!success && a->m_ctx)
        wlr_log(WLR_ERROR, "volume: the sound server refused a change: %s", pa_strerror(pa_context_errno(a->m_ctx)));
    if (a->changed)
        a->changed(); // changing() is over
}

// the level on screen (not for the output while the slider shows it)
void Audio::showLevel(bool input) {
    AudioDevice *d = defaultDevice(input);
    if (!d || !m_server.levelOsd)
        return;
    if (!input && m_server.volumeSlider && m_server.volumeSlider->visible())
        return;
    m_server.levelOsd->show(input ? "Microphone" : "Volume", d->percent, d->muted);
}

// What the server has is known: a change is computed from it (a held key
// adds up from what it asked for), shown at once and sent.
void Audio::changeVolume(const LevelChange &c) {
    if (!usable())
        return;
    AudioDevice *d = defaultDevice(false);
    if (!d)
        return;
    d->percent = applyLevelChange(d->percent, c);
    pa_cvolume cv = scaled(m_sinkChannels[d->index], d->percent);
    m_sinkChannels[d->index] = channelsOf(cv);
    sent();
    unref(pa_context_set_sink_volume_by_index(m_ctx, d->index, &cv, opDone, this));
    update();
    showLevel(false);
}

void Audio::toggleMute(bool input) {
    if (!usable())
        return;
    AudioDevice *d = defaultDevice(input);
    if (!d)
        return;
    d->muted = !d->muted;
    sent();
    if (input)
        unref(pa_context_set_source_mute_by_index(m_ctx, d->index, d->muted, opDone, this));
    else
        unref(pa_context_set_sink_mute_by_index(m_ctx, d->index, d->muted, opDone, this));
    update();
    showLevel(input);
}

void Audio::setDefault(bool input, const std::string &name) {
    if (!usable() || name.empty())
        return;
    (input ? m_setup.defaultSource : m_setup.defaultSink) = name;
    sent();
    if (input)
        unref(pa_context_set_default_source(m_ctx, name.c_str(), opDone, this));
    else
        unref(pa_context_set_default_sink(m_ctx, name.c_str(), opDone, this));
    update();
}

void Audio::setStreamVolume(uint32_t stream, int percent) {
    AudioStream *s = streamMut(stream);
    if (!usable() || !s)
        return;
    s->percent = std::clamp(percent, 0, 100);
    pa_cvolume cv = scaled(m_streamChannels[stream], s->percent);
    m_streamChannels[stream] = channelsOf(cv);
    sent();
    unref(pa_context_set_sink_input_volume(m_ctx, stream, &cv, opDone, this));
    update();
}

void Audio::toggleStreamMute(uint32_t stream) {
    AudioStream *s = streamMut(stream);
    if (!usable() || !s)
        return;
    s->muted = !s->muted;
    sent();
    unref(pa_context_set_sink_input_mute(m_ctx, stream, s->muted, opDone, this));
    update();
}

void Audio::moveStream(uint32_t stream, const std::string &sink) {
    AudioStream *s = streamMut(stream);
    if (!usable() || !s)
        return;
    for (const AudioDevice &d : m_setup.sinks)
        if (d.name == sink)
            s->sink = d.index;
    sent();
    unref(pa_context_move_sink_input_by_name(m_ctx, stream, sink.c_str(), opDone, this));
    update();
}

std::string Audio::describe() const {
    auto flag = [](bool b) { return b ? "1" : "0"; };
    std::string o = std::string("connected=") + flag(m_ready);
    o += "\tlevel=" + (m_output ? std::to_string(m_output->percent) : std::string("-"));
    o += "\tmuted=" + (m_output ? std::string(flag(m_output->muted)) : std::string("-"));
    o += "\tinput_muted=" + (m_inputMuted ? std::string(flag(*m_inputMuted)) : std::string("-"));
    o += "\tdefault=" + (m_setup.defaultSink.empty() ? std::string("-") : m_setup.defaultSink);
    o += "\tchanging=" + std::to_string(m_pending) + "\n";
    return o;
}

} // namespace fbwl
