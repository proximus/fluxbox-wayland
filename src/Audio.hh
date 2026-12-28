// Audio.hh - the volume of the default output and the microphone's mute,
// for SetVolume, ToggleMute and ToggleMicMute (the volume keys): through
// wpctl (PipeWire), else pactl, one at a time; changes asked for meanwhile
// (a held key) are added up. The level is shown after each (LevelOsd).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "AudioCommands.hh"

#include <deque>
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

    // The outputs, inputs and the programs playing (pactl; the volume
    // menu), as read last and kept current while following; `changed` is
    // told. hasSetup: read at least once (pactl is there and answered).
    const AudioSetup &setup() const { return m_setup; }
    bool hasSetup() const { return m_hasSetup; }
    const AudioStream *stream(uint32_t index) const;
    // Changes to them: shown at once, run one at a time in order (a
    // stream's volume asked for again while waiting: only the last one),
    // then read back.
    void setDefault(bool input, const std::string &name);
    void setStreamVolume(uint32_t stream, int percent);
    void toggleStreamMute(uint32_t stream);
    void moveStream(uint32_t stream, const std::string &sink);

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
    // an event: soon (events come in bursts); the level, the setup or both
    void refreshSoon(bool level, bool setup);
    void readSetup();
    struct SetupRead {
        unsigned gen = 0;
        std::vector<std::vector<std::string>> queries;
        std::vector<std::string> outs;
    };
    void readSetupStep(const std::shared_ptr<SetupRead> &r);
    AudioStream *streamMut(uint32_t index);
    void tell() { if (changed) changed(); }
    struct Op {
        std::string key; // same key, still waiting: replaced
        std::vector<std::string> argv;
        bool level = false; // the default output changed: its level too
    };
    void runOp(Op op);
    void nextOp();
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
    bool m_wantLevel = false, m_wantSetup = false;
    bool m_pactl = false; // the setup needs pactl
    AudioSetup m_setup;
    bool m_hasSetup = false, m_readingSetup = false, m_setupAgain = false;
    std::deque<Op> m_ops;
    bool m_opRunning = false;
    unsigned m_opGen = 0; // counts changes: a setup read before one is stale
    wl_event_source *m_refreshTimer = nullptr, *m_retryTimer = nullptr;
};

} // namespace fbwl
