// Audio.cc - the volume keys' volume and mute.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Audio.hh"

#include "LevelOsd.hh"
#include "Process.hh"
#include "Programs.hh"
#include "Server.hh"
#include "VolumeSlider.hh"

#include <algorithm>
#include <cstdlib>
#include <memory>

namespace fbwl {

bool Audio::ready() {
    if (!m_looked) {
        m_looked = true;
        const char *path = getenv("PATH");
        if (!findProgram("wpctl", path).empty())
            m_tool = AudioTool::Wpctl;
        else if (!findProgram("pactl", path).empty())
            m_tool = AudioTool::Pactl;
    }
    if (!m_tool && !m_saidNone) {
        m_saidNone = true;
        wlr_log(WLR_ERROR, "volume: neither wpctl (PipeWire) nor pactl (PulseAudio) is installed");
    }
    return m_tool.has_value();
}

void Audio::changeVolume(const LevelChange &c) {
    if (!ready())
        return;
    if (m_change && c.relative && m_change->relative)
        m_change->percent += c.percent; // a held key: added up
    else
        m_change = c;
    runNext();
}

void Audio::toggleMute(bool input) {
    if (!ready())
        return;
    ++(input ? m_toggleIn : m_toggleOut);
    runNext();
}

void Audio::query(bool input, Then then) {
    auto q = std::make_shared<Query>();
    q->steps = audioGetLevel(*m_tool, input);
    q->then = std::move(then);
    queryStep(q, 0);
}

// pactl asks twice (the volume, the mute): one after the other, their
// answers together
void Audio::queryStep(const std::shared_ptr<Query> &q, size_t i) {
    if (i == q->steps.size()) {
        q->then(parseAudioLevel(*m_tool, q->out));
        return;
    }
    m_server.processes->run(q->steps[i], [this, q, i](int, const std::string &o) {
        q->out += o;
        queryStep(q, i + 1);
    });
}

void Audio::showLevel(bool input, const std::optional<AudioLevel> &l) {
    store(input, l);
    // the open volume slider shows the volume itself
    bool slider = !input && m_server.volumeSlider && m_server.volumeSlider->visible();
    if (l && m_server.levelOsd && !slider)
        m_server.levelOsd->show(input ? "Microphone" : "Volume", l->percent, l->muted);
}

void Audio::store(bool input, const std::optional<AudioLevel> &l) {
    if (!l)
        return;
    bool differs;
    if (input) {
        differs = m_inputMuted != l->muted;
        m_inputMuted = l->muted;
    } else {
        differs = !m_output || m_output->percent != l->percent || m_output->muted != l->muted;
        m_output = l;
    }
    if (differs && changed)
        changed();
}

Audio::~Audio() {
    if (m_watch && m_server.processes)
        m_server.processes->stop(m_watch);
    if (m_refreshTimer)
        wl_event_source_remove(m_refreshTimer);
    if (m_retryTimer)
        wl_event_source_remove(m_retryTimer);
}

void Audio::follow() {
    if (m_following || !ready())
        return;
    m_following = true;
    m_pactl = !findProgram("pactl", getenv("PATH")).empty();
    refresh();
    readSetup();
    subscribe();
}

void Audio::refresh() {
    if (m_refreshing) {
        m_refreshAgain = true;
        return;
    }
    m_refreshing = true;
    query(false, [this](std::optional<AudioLevel> out) {
        store(false, out);
        query(true, [this](std::optional<AudioLevel> in) {
            store(true, in);
            m_refreshing = false;
            if (m_refreshAgain) {
                m_refreshAgain = false;
                refresh();
            }
        });
    });
}

void Audio::refreshSoon(bool level, bool setup) {
    m_wantLevel |= level;
    m_wantSetup |= setup;
    if (!m_refreshTimer)
        m_refreshTimer = wl_event_loop_add_timer(m_server.loop, [](void *d) {
            auto *self = static_cast<Audio *>(d);
            bool l = self->m_wantLevel, s = self->m_wantSetup;
            self->m_wantLevel = self->m_wantSetup = false;
            if (l)
                self->refresh();
            if (s)
                self->readSetup();
            return 0;
        }, this);
    wl_event_source_timer_update(m_refreshTimer, 30);
}

void Audio::readSetup() {
    if (!m_pactl)
        return;
    if (m_readingSetup) {
        m_setupAgain = true;
        return;
    }
    m_readingSetup = true;
    auto r = std::make_shared<SetupRead>();
    r->gen = m_opGen;
    r->queries = audioSetupQueries();
    readSetupStep(r);
}

// the questions one after the other; then the answers together
void Audio::readSetupStep(const std::shared_ptr<SetupRead> &r) {
    if (r->outs.size() < r->queries.size()) {
        m_server.processes->run(r->queries[r->outs.size()], [this, r](int, const std::string &o) {
            r->outs.push_back(o);
            readSetupStep(r);
        });
        return;
    }
    m_readingSetup = false;
    // read before a change was made (or while one runs): not what it is
    // now; read again once the changes are done (nextOp)
    bool stale = r->gen != m_opGen || m_opRunning || !m_ops.empty();
    if (!stale) {
        if (auto a = parseAudioSetup(r->outs[0], r->outs[1], r->outs[2], r->outs[3])) {
            m_setup = std::move(*a);
            m_hasSetup = true;
            tell();
        }
    }
    if (m_setupAgain) {
        m_setupAgain = false;
        readSetup();
    }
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

void Audio::runOp(Op op) {
    ++m_opGen;
    if (!op.key.empty())
        for (Op &w : m_ops)
            if (w.key == op.key) {
                w = std::move(op);
                return;
            }
    m_ops.push_back(std::move(op));
    nextOp();
}

void Audio::nextOp() {
    if (m_opRunning)
        return;
    if (m_ops.empty()) {
        readSetup(); // what the changes made
        return;
    }
    Op op = std::move(m_ops.front());
    m_ops.pop_front();
    m_opRunning = true;
    bool level = op.level;
    m_server.processes->run(op.argv, [this, level](int, const std::string &) {
        m_opRunning = false;
        if (level)
            refresh();
        nextOp();
    });
}

void Audio::setDefault(bool input, const std::string &name) {
    if (!m_pactl || name.empty())
        return;
    (input ? m_setup.defaultSource : m_setup.defaultSink) = name;
    tell();
    runOp({{}, audioSetDefault(input, name), !input});
}

void Audio::setStreamVolume(uint32_t stream, int percent) {
    AudioStream *s = streamMut(stream);
    if (!m_pactl || !s)
        return;
    s->percent = std::clamp(percent, 0, 100);
    tell();
    runOp({"volume " + std::to_string(stream), audioSetStreamVolume(stream, s->percent), false});
}

void Audio::toggleStreamMute(uint32_t stream) {
    AudioStream *s = streamMut(stream);
    if (!m_pactl || !s)
        return;
    s->muted = !s->muted;
    tell();
    runOp({{}, audioToggleStreamMute(stream), false});
}

void Audio::moveStream(uint32_t stream, const std::string &sink) {
    AudioStream *s = streamMut(stream);
    if (!m_pactl || !s)
        return;
    for (const AudioDevice &d : m_setup.sinks)
        if (d.name == sink)
            s->sink = d.index;
    tell();
    runOp({{}, audioMoveStream(stream, sink), false});
}

// pactl subscribe: "Event 'change' on sink #56", "... on source #57",
// "... on server" (another default); streams (sink-input) are not the level
void Audio::subscribe() {
    if (findProgram("pactl", getenv("PATH")).empty()) {
        if (!m_saidNoEvents)
            wlr_log(WLR_INFO, "volume: no pactl: changes made elsewhere are not followed");
        m_saidNoEvents = true;
        return;
    }
    m_watch = m_server.processes->watch(
        {"pactl", "subscribe"},
        [this](const std::string &line) {
            // the outputs, inputs, the default: the level and the setup; a
            // program's stream, a card (its profile: other outputs): the setup
            bool device = line.find(" on sink #") != std::string::npos ||
                          line.find(" on source #") != std::string::npos ||
                          line.find(" on server") != std::string::npos;
            bool other = line.find(" on sink-input #") != std::string::npos ||
                         line.find(" on card #") != std::string::npos;
            if (device || other)
                refreshSoon(device, true);
        },
        [this](int, const std::string &) {
            m_watch = 0;
            // PipeWire restarted, or pactl ended: again in a moment
            if (!m_retryTimer)
                m_retryTimer = wl_event_loop_add_timer(m_server.loop, [](void *d) {
                    auto *self = static_cast<Audio *>(d);
                    self->subscribe();
                    self->refresh();
                    return 0;
                }, this);
            wl_event_source_timer_update(m_retryTimer, 2000);
        });
}

// One change at a time: read the level, set the new one, read it back for
// the display; then what was asked for meanwhile.
void Audio::runNext() {
    if (m_busy)
        return;
    if (m_toggleOut || m_toggleIn) {
        bool input = m_toggleIn > 0;
        int &n = input ? m_toggleIn : m_toggleOut;
        bool odd = n % 2 == 1; // toggled twice: as it was
        n = 0;
        if (!odd) {
            runNext();
            return;
        }
        m_busy = true;
        m_server.processes->run(audioToggleMute(*m_tool, input), [this, input](int, const std::string &) {
            query(input, [this, input](std::optional<AudioLevel> l) {
                m_busy = false; // done before it is told (changing())
                showLevel(input, l);
                runNext();
            });
        });
        return;
    }
    if (!m_change)
        return;
    LevelChange c = *m_change;
    m_change.reset();
    m_busy = true;
    query(false, [this, c](std::optional<AudioLevel> before) {
        if (!before) {
            wlr_log(WLR_ERROR, "volume: could not read the level of the default output");
            m_busy = false;
            runNext();
            return;
        }
        int target = applyLevelChange(before->percent, c);
        m_server.processes->run(audioSetVolume(*m_tool, target), [this](int, const std::string &) {
            query(false, [this](std::optional<AudioLevel> l) {
                m_busy = false;
                showLevel(false, l);
                runNext();
            });
        });
    });
}

} // namespace fbwl
