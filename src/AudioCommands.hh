// AudioCommands.hh - what the volume keys and commands (SetVolume,
// ToggleMute, ToggleMicMute) run: the programs' arguments and how their
// answers read. PipeWire's wpctl, else PulseAudio's pactl (PipeWire's
// pipewire-pulse too).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fbwl {

// A level change: "+5%", "-5%" (relative), "50%" or "50" (absolute).
struct LevelChange {
    bool relative = true;
    int percent = 0; // signed when relative
};
std::optional<LevelChange> parseLevelChange(const std::string &s);
// the level after a change, kept within 0..100
int applyLevelChange(int level, const LevelChange &c);

enum class AudioTool { Wpctl, Pactl };

struct AudioLevel {
    int percent = 0;
    bool muted = false;
};

// the arguments (argv) for the default output (sink) or input (source)
std::vector<std::string> audioSetVolume(AudioTool t, int percent);
std::vector<std::string> audioToggleMute(AudioTool t, bool input);
// the question for the level, and the answer read: wpctl get-volume
// ("Volume: 0.45 [MUTED]"); pactl needs two: get-sink-volume and
// get-sink-mute, their outputs together
std::vector<std::vector<std::string>> audioGetLevel(AudioTool t, bool input);
std::optional<AudioLevel> parseAudioLevel(AudioTool t, const std::string &out);

// the speaker for a level (the icon theme's audio-volume-* symbolic
// icons): muted (also at 0), low, medium, high; medium while unknown
std::string volumeIconName(const std::optional<AudioLevel> &l);

// --- the devices and the programs playing (the volume menu) -----------------
// PulseAudio's names, through pactl (PipeWire's pipewire-pulse too)

struct AudioDevice {
    uint32_t index = 0;
    std::string name;        // alsa_output.pci-0000_08_00.1.hdmi-stereo
    std::string description; // "GA104 High Definition Audio Controller Digital Stereo (HDMI)"
    int percent = 0;
    bool muted = false;
};

// a program's stream (sink input)
struct AudioStream {
    uint32_t index = 0;
    uint32_t sink = 0;   // the output it plays on (AudioDevice::index)
    std::string app;     // application.name: "Firefox"
    std::string media;   // media.name: the video's title
    int percent = 0;
    bool muted = false;
};

struct AudioSetup {
    std::string defaultSink, defaultSource;
    std::vector<AudioDevice> sinks;
    std::vector<AudioDevice> sources; // microphones: no monitors of outputs
    std::vector<AudioStream> streams;
};

// the questions, in this order: pactl --format=json info, list sinks,
// list sources, list sink-inputs; and their answers read together
std::vector<std::vector<std::string>> audioSetupQueries();
std::optional<AudioSetup> parseAudioSetup(const std::string &info, const std::string &sinks,
                                          const std::string &sources, const std::string &streams);
// the arguments for: the default output or input; a stream's volume, its
// mute, the output it plays on
std::vector<std::string> audioSetDefault(bool input, const std::string &name);
std::vector<std::string> audioSetStreamVolume(uint32_t stream, int percent);
std::vector<std::string> audioToggleStreamMute(uint32_t stream);
std::vector<std::string> audioMoveStream(uint32_t stream, const std::string &sink);

} // namespace fbwl
