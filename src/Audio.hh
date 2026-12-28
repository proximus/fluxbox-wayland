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

struct wl_event_source;

namespace fbwl {

class Server;

class Audio {
public:
    explicit Audio(Server &s) : m_server(s) {}
    ~Audio();
    Audio(const Audio &) = delete;
    Audio &operator=(const Audio &) = delete;
    void changeVolume(const LevelChange &c);
    void setVolume(int percent) { changeVolume({false, percent}); }
    void toggleMute(bool input);

    // The default output's level and whether the microphone is muted, as
    // read last (nullopt: not read yet); `changed` is told when they change
    // (the toolbar's volume tool, an open volume menu).
    const std::optional<AudioLevel> &output() const { return m_output; }
    std::optional<bool> inputMuted() const { return m_inputMuted; }
    std::function<void()> changed;
    // Keep them current also for changes made elsewhere (the keys of
    // another program, pasystray, a program's own volume): PipeWire's
    // (PulseAudio's) change events, pactl subscribe. Read them now.
    void follow();
    // a change asked for is not read back yet (the slider keeps showing
    // the level asked for until then)
    bool changing() const { return m_busy || m_change.has_value() || m_toggleOut || m_toggleIn; }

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
    void store(bool input, const std::optional<AudioLevel> &l); // and tell `changed`
    void refresh();         // read both again
    void refreshSoon();     // an event: soon (events come in bursts)
    void subscribe();

    Server &m_server;
    std::optional<AudioTool> m_tool;
    bool m_looked = false, m_saidNone = false;
    bool m_busy = false;
    // waiting: a volume change (relative ones added up), mute toggles
    std::optional<LevelChange> m_change;
    int m_toggleOut = 0, m_toggleIn = 0;
    std::optional<AudioLevel> m_output;
    std::optional<bool> m_inputMuted;
    bool m_following = false, m_refreshing = false, m_refreshAgain = false, m_saidNoEvents = false;
    unsigned m_watch = 0;                 // pactl subscribe
    wl_event_source *m_refreshTimer = nullptr, *m_retryTimer = nullptr;
};

} // namespace fbwl
