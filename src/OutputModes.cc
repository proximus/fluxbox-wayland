// OutputModes.cc - choosing the initial mode of a monitor.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "OutputModes.hh"
#include "StringUtil.hh"

#include <algorithm>
#include <cstdio>

namespace fbwl {

ModePolicy parseModePolicy(const std::string &s) {
    return toLower(trim(s)) == "preferred" ? ModePolicy::Preferred : ModePolicy::Highest;
}

std::vector<size_t> modeCandidates(const std::vector<ModeInfo> &modes, ModePolicy policy) {
    std::vector<size_t> out;
    if (modes.empty())
        return out;
    // the preferred mode; without one the largest resolution counts as preferred
    size_t pref = 0;
    bool have_pref = false;
    for (size_t i = 0; i < modes.size(); ++i)
        if (modes[i].preferred) {
            pref = i;
            have_pref = true;
            break;
        }
    if (!have_pref)
        for (size_t i = 1; i < modes.size(); ++i) {
            long a = long(modes[i].width) * modes[i].height, b = long(modes[pref].width) * modes[pref].height;
            if (a > b || (a == b && modes[i].refresh > modes[pref].refresh))
                pref = i;
        }
    const int pw = modes[pref].width, ph = modes[pref].height;

    std::vector<size_t> same, other;
    for (size_t i = 0; i < modes.size(); ++i)
        (modes[i].width == pw && modes[i].height == ph ? same : other).push_back(i);
    // highest refresh first; for equal rates keep the preferred one first
    std::stable_sort(same.begin(), same.end(), [&](size_t a, size_t b) {
        if (modes[a].refresh != modes[b].refresh)
            return modes[a].refresh > modes[b].refresh;
        return modes[a].preferred && !modes[b].preferred;
    });
    if (policy == ModePolicy::Preferred) {
        out.push_back(pref);
        for (size_t i : same)
            if (i != pref)
                out.push_back(i);
    } else {
        out = same;
    }
    std::stable_sort(other.begin(), other.end(), [&](size_t a, size_t b) {
        long aa = long(modes[a].width) * modes[a].height, ab = long(modes[b].width) * modes[b].height;
        if (aa != ab)
            return aa > ab;
        return modes[a].refresh > modes[b].refresh;
    });
    out.insert(out.end(), other.begin(), other.end());
    return out;
}

std::string describeMode(const ModeInfo &m) {
    char buf[64];
    snprintf(buf, sizeof buf, "%dx%d @ %.3f Hz", m.width, m.height, m.refresh / 1000.0);
    return buf;
}

} // namespace fbwl
