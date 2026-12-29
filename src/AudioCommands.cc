// AudioCommands.cc - level changes, the volume in percent, the speaker.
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

int volumePercent(uint32_t volume) {
    return static_cast<int>(std::lround(volume * 100.0 / 65536));
}

uint32_t volumeFromPercent(int percent) {
    return static_cast<uint32_t>(std::lround(std::max(percent, 0) * 65536 / 100.0));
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
