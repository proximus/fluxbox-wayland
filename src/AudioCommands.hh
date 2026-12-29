// AudioCommands.hh - what the volume keys, commands (SetVolume,
// ToggleMute, ToggleMicMute) and the volume tool work with: level changes,
// the levels, the outputs, inputs and programs playing, and the volume in
// percent (Audio talks to the sound server).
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

struct AudioLevel {
    int percent = 0;
    bool muted = false;
};

// PulseAudio's volume (65536, PA_VOLUME_NORM, is 100 %) in percent as
// pavucontrol shows it, and back
int volumePercent(uint32_t volume);
uint32_t volumeFromPercent(int percent);

// the speaker for a level (the icon theme's audio-volume-* symbolic
// icons): muted (also at 0), low, medium, high; medium while unknown
std::string volumeIconName(const std::optional<AudioLevel> &l);

// --- the outputs, inputs and the programs playing (the volume menu) ---------
// PulseAudio's objects (PipeWire's through pipewire-pulse)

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

} // namespace fbwl
