// Audio.hh - the volume of the default output and the microphone's mute,
// for SetVolume, ToggleMute and ToggleMicMute (the volume keys): through
// wpctl (PipeWire), else pactl, one at a time; changes asked for meanwhile
// (a held key) are added up. The level is shown after each (LevelOsd).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "AudioCommands.hh"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace fbwl {

class Server;

class Audio {
public:
    explicit Audio(Server &s) : m_server(s) {}
    void changeVolume(const LevelChange &c);
    void toggleMute(bool input);

private:
    bool ready(); // the tool found (once), else said once
    void runNext();
    using Then = std::function<void(std::optional<AudioLevel>)>;
    struct Query {
        std::vector<std::vector<std::string>> steps;
        std::string out;
        Then then;
    };
    void query(bool input, Then then);
    void queryStep(const std::shared_ptr<Query> &q, size_t i);
    void showLevel(bool input, const std::optional<AudioLevel> &l);

    Server &m_server;
    std::optional<AudioTool> m_tool;
    bool m_looked = false, m_saidNone = false;
    bool m_busy = false;
    // waiting: a volume change (relative ones added up), mute toggles
    std::optional<LevelChange> m_change;
    int m_toggleOut = 0, m_toggleIn = 0;
};

} // namespace fbwl
