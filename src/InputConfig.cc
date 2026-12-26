// InputConfig.cc - keyboard and pointer settings from init-wayland.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "InputConfig.hh"
#include "StringUtil.hh"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace fbwl {

namespace {

std::string envStr(const EnvLookup &env, const char *name) {
    const char *v = env ? env(name) : nullptr;
    return v ? std::string(v) : std::string();
}

std::optional<int> toNumber(const std::string &s) {
    std::string v = trim(s);
    if (v.empty())
        return std::nullopt;
    char *end = nullptr;
    long n = strtol(v.c_str(), &end, 10);
    if (!end || *end != '\0')
        return std::nullopt;
    return static_cast<int>(std::clamp(n, -1000000L, 1000000L));
}

std::optional<bool> toBool(const std::string &s) {
    std::string v = toLower(trim(s));
    if (v == "true" || v == "yes" || v == "on" || v == "1")
        return true;
    if (v == "false" || v == "no" || v == "off" || v == "0")
        return false;
    return std::nullopt;
}

std::optional<double> toSpeed(const std::string &s) {
    std::string v = trim(s);
    if (v.empty())
        return std::nullopt;
    char *end = nullptr;
    double d = strtod(v.c_str(), &end);
    if (!end || *end != '\0' || std::isnan(d))
        return std::nullopt;
    return std::clamp(d, -1.0, 1.0);
}

} // namespace

KeyboardSettings resolveKeyboard(const SettingLookup &cfg, const EnvLookup &env, const KeyboardConfig &system) {
    KeyboardSettings k;
    auto c = [&](const char *name) { return trim(cfg ? cfg(std::string("session.keyboard.") + name) : ""); };
    // the layout and its variant from the first place that names a layout
    std::string cl = c("layout"), el = trim(envStr(env, "XKB_DEFAULT_LAYOUT"));
    if (!cl.empty()) {
        k.xkb.layout = cl;
        k.xkb.variant = c("variant");
        k.source = "init-wayland";
    } else if (!el.empty()) {
        k.xkb.layout = el;
        k.xkb.variant = trim(envStr(env, "XKB_DEFAULT_VARIANT"));
        k.source = "environment";
    } else if (!system.layout.empty()) {
        k.xkb.layout = system.layout;
        k.xkb.variant = system.variant;
        k.source = "system";
    } else {
        k.source = "default";
    }
    // model and options each from the first place that has them
    auto first = [](const std::string &a, const std::string &b, const std::string &d) {
        return !a.empty() ? a : !b.empty() ? b : d;
    };
    k.xkb.model = first(c("model"), trim(envStr(env, "XKB_DEFAULT_MODEL")), system.model);
    k.xkb.options = first(c("options"), trim(envStr(env, "XKB_DEFAULT_OPTIONS")), system.options);
    k.keymapFile = c("keymapFile");
    if (auto r = toNumber(first(c("repeatRate"), envStr(env, "FBWL_REPEAT_RATE"), "")))
        k.repeatRate = std::clamp(*r, 0, 200);
    if (auto d = toNumber(first(c("repeatDelay"), envStr(env, "FBWL_REPEAT_DELAY"), "")))
        k.repeatDelay = std::clamp(*d, 100, 5000);
    return k;
}

std::vector<XkbLayoutInfo> parseXkbLayoutList(const std::string &text) {
    std::vector<XkbLayoutInfo> layouts;
    std::vector<std::pair<std::string, std::pair<std::string, std::string>>> variants; // layout, (code, name)
    std::string section;
    for (const std::string &raw : split(text, '\n', false)) {
        if (!raw.empty() && raw[0] == '!') {
            section = trim(raw.substr(1));
            continue;
        }
        std::string line = trim(raw);
        if (line.empty())
            continue;
        size_t sp = line.find_first_of(" \t");
        if (sp == std::string::npos)
            continue;
        std::string code = line.substr(0, sp), rest = trim(line.substr(sp));
        if (section == "layout") {
            // "custom": XKB's place for a layout file of one's own, no layout
            if (code != "custom")
                layouts.push_back({code, rest, {}});
        } else if (section == "variant") {
            // "nodeadkeys      de: German (no dead keys)"
            size_t colon = rest.find(':');
            if (colon == std::string::npos)
                continue;
            variants.push_back({trim(rest.substr(0, colon)), {code, trim(rest.substr(colon + 1))}});
        }
    }
    for (auto &[layout, v] : variants)
        for (auto &l : layouts)
            if (l.code == layout) {
                l.variants.push_back(v);
                break;
            }
    auto byName = [](const auto &a, const auto &b) { return toLower(a) < toLower(b); };
    std::sort(layouts.begin(), layouts.end(), [&](const XkbLayoutInfo &a, const XkbLayoutInfo &b) {
        return byName(a.name, b.name);
    });
    for (auto &l : layouts)
        std::sort(l.variants.begin(), l.variants.end(),
                  [&](const auto &a, const auto &b) { return byName(a.second, b.second); });
    return layouts;
}

std::string xkbLayoutListPath() {
    const char *root = getenv("XKB_CONFIG_ROOT");
    return std::string(root && *root ? root : "/usr/share/X11/xkb") + "/rules/evdev.lst";
}

namespace {

std::vector<std::string> listOf(const std::string &s) {
    std::vector<std::string> v = split(s, ',', false);
    for (auto &x : v)
        x = trim(x);
    if (v.size() == 1 && v[0].empty())
        v.clear();
    return v;
}

void joinBack(const std::vector<std::string> &ls, std::vector<std::string> vs, std::string &layouts,
              std::string &variants) {
    vs.resize(ls.size());
    layouts.clear();
    for (size_t i = 0; i < ls.size(); ++i)
        layouts += (i ? "," : "") + ls[i];
    bool any = false;
    for (const auto &v : vs)
        any |= !v.empty();
    variants.clear();
    if (any)
        for (size_t i = 0; i < vs.size(); ++i)
            variants += (i ? "," : "") + vs[i];
}

} // namespace

void addKeyboardLayout(std::string &layouts, std::string &variants, const std::string &code,
                       const std::string &variant) {
    std::vector<std::string> ls = listOf(layouts), vs = listOf(variants);
    vs.resize(ls.size());
    ls.push_back(trim(code));
    vs.push_back(trim(variant));
    joinBack(ls, vs, layouts, variants);
}

void removeKeyboardLayout(std::string &layouts, std::string &variants, size_t index) {
    std::vector<std::string> ls = listOf(layouts), vs = listOf(variants);
    vs.resize(ls.size());
    if (index >= ls.size())
        return;
    ls.erase(ls.begin() + static_cast<long>(index));
    vs.erase(vs.begin() + static_cast<long>(index));
    joinBack(ls, vs, layouts, variants);
}

std::string layoutShortName(const std::string &layouts, const std::string &variants, size_t index,
                            const std::string &fallback) {
    std::vector<std::string> ls = split(layouts, ',', false), vs = split(variants, ',', false);
    for (auto &l : ls)
        l = trim(l);
    for (auto &v : vs)
        v = trim(v);
    if (index >= ls.size() || ls[index].empty())
        return fallback;
    std::string code = ls[index];
    std::string variant = index < vs.size() ? vs[index] : "";
    bool twice = false;
    for (size_t i = 0; i < ls.size(); ++i)
        twice |= i != index && ls[i] == code;
    return twice && !variant.empty() ? code + "(" + variant + ")" : code;
}

PointerSettings resolvePointer(const SettingLookup &cfg, const EnvLookup &env, bool touchpad) {
    PointerSettings p;
    // a touchpad setting, else the pointer one
    auto get = [&](const char *name) {
        std::string v;
        if (touchpad && cfg)
            v = trim(cfg(std::string("session.touchpad.") + name));
        if (v.empty() && cfg)
            v = trim(cfg(std::string("session.pointer.") + name));
        return v;
    };
    p.accelSpeed = toSpeed(get("accelSpeed"));
    std::string prof = toLower(get("accelProfile"));
    if (prof == "flat")
        p.flatAccel = true;
    else if (prof == "adaptive")
        p.flatAccel = false;
    p.naturalScroll = toBool(get("naturalScroll"));
    if (!p.naturalScroll && !envStr(env, "FBWL_NATURAL_SCROLL").empty())
        p.naturalScroll = true;
    p.leftHanded = toBool(get("leftHanded"));
    if (touchpad) {
        auto t = [&](const char *name) { return cfg ? trim(cfg(std::string("session.touchpad.") + name)) : std::string(); };
        p.tap = toBool(t("tap"));
        if (!p.tap)
            p.tap = true; // like before: a touchpad taps
        p.disableWhileTyping = toBool(t("disableWhileTyping"));
        if (!p.disableWhileTyping)
            p.disableWhileTyping = true;
        std::string m = toLower(t("clickMethod"));
        if (m == "clickfinger")
            p.clickFinger = true;
        else if (m == "buttonareas")
            p.clickFinger = false;
    }
    return p;
}

} // namespace fbwl
