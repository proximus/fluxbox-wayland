// AudioCommands.hh - what the volume keys and commands (SetVolume,
// ToggleMute, ToggleMicMute) run: the programs' arguments and how their
// answers read. PipeWire's wpctl, else PulseAudio's pactl (PipeWire's
// pipewire-pulse too).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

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

} // namespace fbwl
