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

} // namespace fbwl
