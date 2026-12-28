// Audio.cc - the volume keys' volume and mute.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Audio.hh"

#include "LevelOsd.hh"
#include "Process.hh"
#include "Programs.hh"
#include "Server.hh"
#include "VolumeSlider.hh"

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
    refresh();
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

void Audio::refreshSoon() {
    if (!m_refreshTimer)
        m_refreshTimer = wl_event_loop_add_timer(m_server.loop, [](void *d) {
            static_cast<Audio *>(d)->refresh();
            return 0;
        }, this);
    wl_event_source_timer_update(m_refreshTimer, 30);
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
            if (line.find(" on sink #") != std::string::npos || line.find(" on source #") != std::string::npos ||
                line.find(" on server") != std::string::npos)
                refreshSoon();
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
