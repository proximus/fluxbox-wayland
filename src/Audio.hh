// Audio.hh - the sound: the default output's level and mute, the
// microphone's mute, the outputs, inputs and the programs playing, for the
// volume keys (SetVolume, ToggleMute, ToggleMicMute) and the toolbar's
// volume tool. It speaks PulseAudio's protocol through libpulse in the
// compositor's main loop (PipeWire through pipewire-pulse, or PulseAudio):
// what the server has comes with its change events, one object at a
// time; changes are sent at once and shown at once (the level on screen,
// LevelOsd). No processes, no polling. Without a server it waits for one;
// when the server goes away (PipeWire restarted) it connects again.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "AudioCommands.hh"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct pa_context;
struct pa_sink_info;
struct pa_source_info;
struct pa_sink_input_info;
struct pa_server_info;
struct wl_event_source;

namespace fbwl {

class Server;
class PulseLoop;

class Audio {
public:
    explicit Audio(Server &s);
    ~Audio();
    Audio(const Audio &) = delete;
    Audio &operator=(const Audio &) = delete;

    void changeVolume(const LevelChange &c);
    void setVolume(int percent) { changeVolume({false, percent}); }
    void toggleMute(bool input);

    // The default output's level and whether the microphone is muted
    // (nullopt: not known yet, no server); `changed` is told when anything
    // here changes (the toolbar's volume tool, an open volume menu, the
    // slider).
    const std::optional<AudioLevel> &output() const { return m_output; }
    std::optional<bool> inputMuted() const { return m_inputMuted; }
    std::function<void()> changed;
    // Connect to the sound server (once; the volume keys do it too).
    void follow();
    // a change sent and not confirmed yet (the slider keeps showing the
    // level asked for until then)
    bool changing() const { return m_pending > 0; }

    // The outputs, inputs (no monitors of outputs) and the programs
    // playing (the volume menu); hasSetup: all of them read once.
    const AudioSetup &setup() const { return m_setup; }
    bool hasSetup() const { return m_ready && m_haveServer && m_haveSinks && m_haveSources && m_haveStreams; }
    const AudioStream *stream(uint32_t index) const;
    void setDefault(bool input, const std::string &name);
    void setStreamVolume(uint32_t stream, int percent);
    void toggleStreamMute(uint32_t stream);
    void moveStream(uint32_t stream, const std::string &sink);

    // _audio: what it knows, "connected=1\tlevel=45\tmuted=0\tinput_muted=0\t
    // default=NAME\tchanging=0" ("-" for what is not known)
    std::string describe() const;

private:
    void connect();
    void disconnect();     // the context gone, what it said forgotten
    void connectSoon();    // again in a moment (the server went away)
    bool usable();         // connected, else said once
    void readAll();
    void onState();
    void onEvent(unsigned type, uint32_t index);
    void storeServer(const pa_server_info *i);
    void storeSink(const pa_sink_info *i);
    void storeSource(const pa_source_info *i);
    void storeStream(const pa_sink_input_info *i);
    void update();         // the default's level from the lists, and tell
    void showLevel(bool input);
    AudioDevice *defaultDevice(bool input);
    AudioStream *streamMut(uint32_t index);
    void sent();           // a change sent: changing() until it is done
    static void opDone(pa_context *, int success, void *self);

    Server &m_server;
    std::unique_ptr<PulseLoop> m_loop;
    pa_context *m_ctx = nullptr;
    wl_event_source *m_retryTimer = nullptr;
    wl_event_source *m_dropIdle = nullptr; // the context dropped after its callback
    bool m_following = false, m_ready = false, m_saidNoServer = false, m_saidNoConnect = false;
    bool m_haveServer = false, m_haveSinks = false, m_haveSources = false, m_haveStreams = false;
    int m_pending = 0;
    AudioSetup m_setup;
    // the channels' volumes (PA_VOLUME_NORM is 100 %) by index: changes
    // keep the balance
    std::map<uint32_t, std::vector<uint32_t>> m_sinkChannels, m_sourceChannels, m_streamChannels;
    std::optional<AudioLevel> m_output;
    std::optional<bool> m_inputMuted;
};

} // namespace fbwl
