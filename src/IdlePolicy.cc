// IdlePolicy.cc - when to switch the monitors off (OLED burn-in protection).
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "IdlePolicy.hh"
#include "StringUtil.hh"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace fbwl {

int64_t parseIdleMinutes(const std::string &s_in, int64_t def, bool allow_always) {
    std::string s = toLower(trim(s_in));
    if (s.empty())
        return def;
    if (s == "never" || s == "no" || s == "off")
        return 0;
    if (allow_always && (s == "always" || s == "-1"))
        return -1;
    char *end = nullptr;
    double min = strtod(s.c_str(), &end);
    if (end == s.c_str() || *end != '\0' || !(min >= 0) || min > 100000)
        return def;
    return static_cast<int64_t>(std::llround(min * 60000));
}

IdleDecision idleDecision(const IdleSettings &cfg, const IdleState &st) {
    IdleDecision d;
    if (cfg.timeoutMs <= 0)
        return d; // never
    // while something keeps it on, look again now and then (not later than
    // one timeout: when the video player is gone it goes off soon)
    const int64_t kPoll = std::min<int64_t>(30000, cfg.timeoutMs);
    if (st.idleMs < cfg.timeoutMs) {
        d.recheckMs = cfg.timeoutMs - st.idleMs;
        return d;
    }
    if (st.inhibited) {
        d.recheckMs = kPoll;
        return d;
    }
    if (st.fullscreen && cfg.fullscreenMs != 0) {
        if (cfg.fullscreenMs < 0) {
            d.recheckMs = kPoll;
            return d;
        }
        if (st.idleMs < cfg.fullscreenMs) {
            d.recheckMs = std::min(kPoll, cfg.fullscreenMs - st.idleMs);
            return d;
        }
    }
    d.offNow = true;
    return d;
}

IdleDecision lockDecision(const IdleSettings &cfg, const IdleState &st) {
    IdleSettings l = cfg;
    l.timeoutMs = cfg.lockMs;
    return idleDecision(l, st);
}

int64_t parseDimAfter(const std::string &s) {
    std::string v = toLower(trim(s));
    if (v.empty() || v == "never" || v == "off" || v == "no")
        return 0;
    char *end = nullptr;
    double sec = strtod(v.c_str(), &end);
    if (!end || end == v.c_str() || *end != '\0' || !(sec > 0))
        return 0;
    return static_cast<int64_t>(std::min(sec, 86400.0) * 1000 + 0.5);
}

double parseDimLevel(const std::string &s, double def) {
    std::string v = trim(s);
    if (!v.empty() && v.back() == '%')
        v.pop_back();
    v = trim(v);
    char *end = nullptr;
    double pct = strtod(v.c_str(), &end);
    if (v.empty() || !end || end == v.c_str() || *end != '\0' || pct != pct)
        return def;
    return std::clamp(pct, 0.0, 100.0) / 100.0;
}

double fadeValue(double from, double to, int64_t elapsedMs, int64_t durationMs) {
    if (durationMs <= 0 || elapsedMs >= durationMs)
        return to;
    if (elapsedMs <= 0)
        return from;
    double t = double(elapsedMs) / double(durationMs);
    t = t * t * (3 - 2 * t); // smoothstep
    return from + (to - from) * t;
}

} // namespace fbwl
