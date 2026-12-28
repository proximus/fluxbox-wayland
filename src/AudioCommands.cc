// AudioCommands.cc - the volume programs' arguments and answers.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "AudioCommands.hh"

#include "Json.hh"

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

std::vector<std::vector<std::string>> audioSetupQueries() {
    return {{"pactl", "--format=json", "info"},
            {"pactl", "--format=json", "list", "sinks"},
            {"pactl", "--format=json", "list", "sources"},
            {"pactl", "--format=json", "list", "sink-inputs"}};
}

namespace {

// the loudest channel, as pavucontrol shows it (65536 is 100 %)
int volumePercent(const Json &volume) {
    double most = -1;
    for (const auto &ch : volume.members)
        most = std::max(most, ch.second["value"].num(-1));
    return most < 0 ? 0 : static_cast<int>(std::lround(most * 100 / 65536));
}

uint32_t index(const Json &v) {
    double n = v.num(-1);
    return n < 0 ? 0 : static_cast<uint32_t>(n);
}

std::optional<std::vector<AudioDevice>> devices(const std::string &text, bool sources) {
    auto j = parseJson(text);
    if (!j || j->type != Json::Type::Array)
        return std::nullopt;
    std::vector<AudioDevice> out;
    for (const Json &d : j->items) {
        // a source that listens to an output is no microphone
        if (sources && (!d["monitor_source"].str().empty() || d["properties"]["device.class"].str() == "monitor"))
            continue;
        AudioDevice a;
        a.index = index(d["index"]);
        a.name = d["name"].str();
        a.description = d["description"].str(a.name);
        a.percent = volumePercent(d["volume"]);
        a.muted = d["mute"].flag();
        if (!a.name.empty())
            out.push_back(std::move(a));
    }
    return out;
}

} // namespace

std::optional<AudioSetup> parseAudioSetup(const std::string &info, const std::string &sinks,
                                          const std::string &sources, const std::string &streams) {
    auto i = parseJson(info);
    auto si = devices(sinks, false), so = devices(sources, true);
    auto st = parseJson(streams);
    if (!i || i->type != Json::Type::Object || !si || !so || !st || st->type != Json::Type::Array)
        return std::nullopt;
    AudioSetup a;
    a.defaultSink = (*i)["default_sink_name"].str();
    a.defaultSource = (*i)["default_source_name"].str();
    a.sinks = std::move(*si);
    a.sources = std::move(*so);
    for (const Json &d : st->items) {
        AudioStream s;
        s.index = index(d["index"]);
        s.sink = index(d["sink"]);
        const Json &p = d["properties"];
        s.app = p["application.name"].str();
        s.media = p["media.name"].str();
        if (s.app.empty())
            s.app = s.media.empty() ? "Stream " + std::to_string(s.index) : s.media;
        s.percent = volumePercent(d["volume"]);
        s.muted = d["mute"].flag();
        a.streams.push_back(std::move(s));
    }
    return a;
}

std::vector<std::string> audioSetDefault(bool input, const std::string &name) {
    return {"pactl", input ? "set-default-source" : "set-default-sink", name};
}

std::vector<std::string> audioSetStreamVolume(uint32_t stream, int percent) {
    return {"pactl", "set-sink-input-volume", std::to_string(stream), std::to_string(std::clamp(percent, 0, 100)) + "%"};
}

std::vector<std::string> audioToggleStreamMute(uint32_t stream) {
    return {"pactl", "set-sink-input-mute", std::to_string(stream), "toggle"};
}

std::vector<std::string> audioMoveStream(uint32_t stream, const std::string &sink) {
    return {"pactl", "move-sink-input", std::to_string(stream), sink};
}

} // namespace fbwl
