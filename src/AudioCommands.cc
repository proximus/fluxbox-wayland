// AudioCommands.cc - the volume programs' arguments and answers.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "AudioCommands.hh"

#include "StringUtil.hh"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace fbwl {

std::optional<LevelChange> parseLevelChange(const std::string &s) {
    std::string t = trim(s);
    if (!t.empty() && t.back() == '%')
        t.pop_back();
    t = trim(t);
    if (t.empty())
        return std::nullopt;
    LevelChange c;
    c.relative = t[0] == '+' || t[0] == '-';
    std::string digits = c.relative ? t.substr(1) : t;
    if (digits.empty() || digits.find_first_not_of("0123456789") != std::string::npos || digits.size() > 3)
        return std::nullopt;
    c.percent = std::atoi(digits.c_str());
    if (c.relative && t[0] == '-')
        c.percent = -c.percent;
    return c;
}

int applyLevelChange(int level, const LevelChange &c) {
    return std::clamp(c.relative ? level + c.percent : c.percent, 0, 100);
}

std::vector<std::string> audioSetVolume(AudioTool t, int percent) {
    std::string p = std::to_string(std::clamp(percent, 0, 100)) + "%";
    if (t == AudioTool::Wpctl)
        return {"wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", p};
    return {"pactl", "set-sink-volume", "@DEFAULT_SINK@", p};
}

std::vector<std::string> audioToggleMute(AudioTool t, bool input) {
    if (t == AudioTool::Wpctl)
        return {"wpctl", "set-mute", input ? "@DEFAULT_AUDIO_SOURCE@" : "@DEFAULT_AUDIO_SINK@", "toggle"};
    return {"pactl", input ? "set-source-mute" : "set-sink-mute", input ? "@DEFAULT_SOURCE@" : "@DEFAULT_SINK@",
            "toggle"};
}

std::vector<std::vector<std::string>> audioGetLevel(AudioTool t, bool input) {
    if (t == AudioTool::Wpctl)
        return {{"wpctl", "get-volume", input ? "@DEFAULT_AUDIO_SOURCE@" : "@DEFAULT_AUDIO_SINK@"}};
    std::string dev = input ? "@DEFAULT_SOURCE@" : "@DEFAULT_SINK@";
    return {{"pactl", input ? "get-source-volume" : "get-sink-volume", dev},
            {"pactl", input ? "get-source-mute" : "get-sink-mute", dev}};
}

std::optional<AudioLevel> parseAudioLevel(AudioTool t, const std::string &out) {
    AudioLevel l;
    if (t == AudioTool::Wpctl) {
        // "Volume: 0.45" or "Volume: 0.45 [MUTED]"
        size_t p = out.find("Volume:");
        if (p == std::string::npos)
            return std::nullopt;
        char *end = nullptr;
        double v = std::strtod(out.c_str() + p + 7, &end);
        if (end == out.c_str() + p + 7)
            return std::nullopt;
        l.percent = static_cast<int>(std::lround(v * 100));
        l.muted = out.find("[MUTED]") != std::string::npos;
        return l;
    }
    // "Volume: front-left: 29491 /  45% / -20.81 dB,   front-right: ..."
    // and "Mute: yes"
    size_t pct = out.find('%');
    if (pct == std::string::npos)
        return std::nullopt;
    size_t b = pct;
    while (b > 0 && out[b - 1] >= '0' && out[b - 1] <= '9')
        --b;
    if (b == pct)
        return std::nullopt;
    l.percent = std::atoi(out.substr(b, pct - b).c_str());
    l.muted = out.find("Mute: yes") != std::string::npos;
    return l;
}

std::string volumeIconName(const std::optional<AudioLevel> &l) {
    if (!l)
        return "audio-volume-medium-symbolic";
    if (l->muted || l->percent == 0)
        return "audio-volume-muted-symbolic";
    if (l->percent >= 67)
        return "audio-volume-high-symbolic";
    if (l->percent >= 34)
        return "audio-volume-medium-symbolic";
    return "audio-volume-low-symbolic";
}

} // namespace fbwl
