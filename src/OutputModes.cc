// OutputModes.cc - choosing the initial mode of a monitor.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "OutputModes.hh"
#include "StringUtil.hh"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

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

bool parseModeSetting(const std::string &s_in, ModeSetting &out) {
    std::string s = toLower(trim(s_in));
    int w = 0, h = 0;
    double hz = 0;
    char x = 0;
    int n = 0;
    if (sscanf(s.c_str(), "%d%c%d%n", &w, &x, &h, &n) < 3 || x != 'x' || w <= 0 || h <= 0)
        return false;
    std::string rest = trim(s.substr(n));
    if (!rest.empty()) {
        if (rest[0] != '@')
            return false;
        rest = trim(rest.substr(1));
        if (rest.size() > 2 && rest.compare(rest.size() - 2, 2, "hz") == 0)
            rest = trim(rest.substr(0, rest.size() - 2));
        char *end = nullptr;
        hz = strtod(rest.c_str(), &end);
        if (end == rest.c_str() || *end != '\0' || hz <= 0 || hz > 2000)
            return false;
    }
    out = {w, h, static_cast<int>(hz * 1000 + 0.5)};
    return true;
}

std::string formatModeSetting(const ModeInfo &m) {
    if (m.refresh <= 0) // unknown (nested/headless outputs)
        return std::to_string(m.width) + "x" + std::to_string(m.height);
    char buf[64];
    snprintf(buf, sizeof buf, "%dx%d@%.2f", m.width, m.height, m.refresh / 1000.0);
    std::string r = buf;
    while (r.back() == '0')
        r.pop_back();
    if (r.back() == '.')
        r.pop_back();
    return r;
}

int findMode(const std::vector<ModeInfo> &modes, const ModeSetting &want) {
    int best = -1;
    for (size_t i = 0; i < modes.size(); ++i) {
        const ModeInfo &m = modes[i];
        if (m.width != want.width || m.height != want.height)
            continue;
        if (want.refresh == 0) {
            if (best < 0 || m.refresh > modes[best].refresh)
                best = static_cast<int>(i);
        } else if (std::abs(m.refresh - want.refresh) <= 500 &&
                   (best < 0 || std::abs(m.refresh - want.refresh) < std::abs(modes[best].refresh - want.refresh))) {
            best = static_cast<int>(i);
        }
    }
    return best;
}

std::vector<Resolution> resolutions(const std::vector<ModeInfo> &modes) {
    std::vector<Resolution> out;
    for (const ModeInfo &mi : modes) {
        auto it = std::find_if(out.begin(), out.end(),
                               [&](const Resolution &r) { return r.width == mi.width && r.height == mi.height; });
        if (it == out.end())
            out.push_back({mi.width, mi.height, mi.preferred});
        else
            it->native |= mi.preferred;
    }
    std::stable_sort(out.begin(), out.end(), [](const Resolution &a, const Resolution &b) {
        long pa = long(a.width) * a.height, pb = long(b.width) * b.height;
        return pa != pb ? pa > pb : a.width > b.width;
    });
    return out;
}

std::vector<ModeInfo> refreshRates(const std::vector<ModeInfo> &modes, int width, int height) {
    std::vector<ModeInfo> out;
    for (const ModeInfo &mi : modes) {
        if (mi.width != width || mi.height != height)
            continue;
        // the same label: one entry (the preferred timing, else the first)
        std::string label = refreshLabel(mi.refresh);
        auto same = std::find_if(out.begin(), out.end(), [&](const ModeInfo &m) { return refreshLabel(m.refresh) == label; });
        if (same == out.end())
            out.push_back(mi);
        else if (mi.preferred && !same->preferred)
            *same = mi;
    }
    std::stable_sort(out.begin(), out.end(), [](const ModeInfo &a, const ModeInfo &b) { return a.refresh > b.refresh; });
    return out;
}

std::string refreshLabel(int mhz) {
    // a whole number when within 0.05 % of it: a monitor's timing a hair
    // off (59.997, 239.99) is "60", "240"; the video rates of TV (x 1000 /
    // 1001, 0.1 % off) keep their decimals: 29.97, 23.98, 59.94 (a limit in
    // Hz made 29.97 and 23.976 "30" and "24", next to the real ones)
    double hz = mhz / 1000.0;
    char buf[32];
    if (hz > 0 && std::abs(hz - std::lround(hz)) < hz * 0.0005)
        snprintf(buf, sizeof buf, "%ld Hz", std::lround(hz));
    else
        snprintf(buf, sizeof buf, "%.2f Hz", hz);
    return buf;
}

std::string describeMode(const ModeInfo &m) {
    char buf[64];
    snprintf(buf, sizeof buf, "%dx%d @ %.3f Hz", m.width, m.height, m.refresh / 1000.0);
    return buf;
}

namespace {
const char *kTransforms[] = {"normal", "90", "180", "270", "flipped", "flipped-90", "flipped-180", "flipped-270"};
}

bool parseTransform(const std::string &s, int &transform) {
    std::string t = toLower(trim(s));
    for (int i = 0; i < 8; ++i)
        if (t == kTransforms[i]) {
            transform = i;
            return true;
        }
    return false;
}

std::string transformName(int transform) { return transform >= 0 && transform < 8 ? kTransforms[transform] : "normal"; }

bool parsePosition(const std::string &s, int &x, int &y) {
    std::string t = trim(s);
    for (char &c : t)
        if (c == ',')
            c = ' ';
    auto w = splitWs(t);
    if (w.size() != 2)
        return false;
    auto a = toInt(w[0]), b = toInt(w[1]);
    if (!a || !b)
        return false;
    x = *a;
    y = *b;
    return true;
}

double autoScale(int widthPx, int heightPx, int widthMm, int heightMm, bool internal) {
    if (widthPx <= 0 || heightPx <= 0 || widthMm < 100 || heightMm < 50)
        return 1.0;
    // TVs and projectors that give the aspect ratio in cm as their size
    if (widthMm == 160 && (heightMm == 90 || heightMm == 100))
        return 1.0;
    // a rotated mode against the EDID's landscape size: compare long sides
    double pxLong = std::max(widthPx, heightPx), pxShort = std::min(widthPx, heightPx);
    double mmLong = std::max(widthMm, heightMm), mmShort = std::min(widthMm, heightMm);
    double shape = (pxLong / pxShort) / (mmLong / mmShort);
    if (shape < 0.85 || shape > 1.15)
        return 1.0;
    double dpi = pxLong * 25.4 / mmLong;
    // more than any monitor or laptop panel: a size that is the aspect
    // ratio in cm (16 x 9), not the size
    if (dpi > 400)
        return 1.0;
    double s = std::round(dpi / (internal ? 135.0 : 110.0) * 4.0) / 4.0;
    return std::clamp(s, 1.0, 3.0);
}

} // namespace fbwl
