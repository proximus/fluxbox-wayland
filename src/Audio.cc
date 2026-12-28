// Audio.cc - the volume keys' volume and mute.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Audio.hh"

#include "LevelOsd.hh"
#include "Process.hh"
#include "Programs.hh"
#include "Server.hh"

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
    if (l && m_server.levelOsd)
        m_server.levelOsd->show(input ? "Microphone" : "Volume", l->percent, l->muted);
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
                showLevel(input, l);
                m_busy = false;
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
                showLevel(false, l);
                m_busy = false;
                runNext();
            });
        });
    });
}

} // namespace fbwl
