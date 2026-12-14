// Color.cc - X11 compatible color specifications.
//
// Supports "#rgb", "#rrggbb", "#rrrrggggbbbb", "rgb:r/g/b" (1-4 hex digits
// per channel), "rgbi:r/g/b" and the X11 color names, read from rgb.txt when
// available with a built-in fallback for the most common names.
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Color.hh"
#include "StringUtil.hh"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <unordered_map>

namespace fbwl {

namespace {

std::string normalizeName(const std::string &s) {
    std::string r;
    for (char c : s)
        if (!std::isspace(static_cast<unsigned char>(c)))
            r += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}

const std::unordered_map<std::string, Color> &colorNames() {
    static std::unordered_map<std::string, Color> names;
    static std::once_flag once;
    std::call_once(once, [] {
        // Built-in subset so things work without rgb.txt installed.
        const struct { const char *n; uint8_t r, g, b; } builtin[] = {
            {"black", 0, 0, 0}, {"white", 255, 255, 255}, {"red", 255, 0, 0},
            {"green", 0, 255, 0}, {"blue", 0, 0, 255}, {"yellow", 255, 255, 0},
            {"cyan", 0, 255, 255}, {"magenta", 255, 0, 255}, {"grey", 190, 190, 190},
            {"gray", 190, 190, 190}, {"darkgrey", 169, 169, 169}, {"darkgray", 169, 169, 169},
            {"lightgrey", 211, 211, 211}, {"lightgray", 211, 211, 211},
            {"orange", 255, 165, 0}, {"navy", 0, 0, 128}, {"darkblue", 0, 0, 139},
            {"darkred", 139, 0, 0}, {"darkgreen", 0, 100, 0}, {"steelblue", 70, 130, 180},
            {"slategrey", 112, 128, 144}, {"slategray", 112, 128, 144},
            {"darkslategrey", 47, 79, 79}, {"darkslategray", 47, 79, 79},
            {"lightsteelblue", 176, 196, 222}, {"gold", 255, 215, 0}, {"brown", 165, 42, 42},
            {"purple", 160, 32, 240}, {"pink", 255, 192, 203}, {"beige", 245, 245, 220},
            {"ivory", 255, 255, 240}, {"silver", 192, 192, 192}, {"maroon", 176, 48, 96},
        };
        for (auto &b : builtin)
            names[b.n] = Color::rgb(b.r, b.g, b.b);
        // grey0 .. grey100 like X11
        for (int i = 0; i <= 100; ++i) {
            auto v = static_cast<uint8_t>(std::lround(i * 255.0 / 100.0));
            names["grey" + std::to_string(i)] = Color::rgb(v, v, v);
            names["gray" + std::to_string(i)] = Color::rgb(v, v, v);
        }
        for (const char *path : {"/usr/share/X11/rgb.txt", "/usr/lib/X11/rgb.txt",
                                 "/etc/X11/rgb.txt", "/usr/share/X11/colors/rgb.txt"}) {
            bool ok = false;
            std::string text = readFile(path, &ok);
            if (!ok)
                continue;
            size_t pos = 0;
            while (pos < text.size()) {
                size_t end = text.find('\n', pos);
                if (end == std::string::npos)
                    end = text.size();
                std::string line = text.substr(pos, end - pos);
                pos = end + 1;
                if (line.empty() || line[0] == '!')
                    continue;
                int r, g, b, n = 0;
                if (sscanf(line.c_str(), " %d %d %d %n", &r, &g, &b, &n) == 3 && n > 0) {
                    std::string name = normalizeName(line.substr(n));
                    if (!name.empty())
                        names[name] = Color::rgb(static_cast<uint8_t>(r), static_cast<uint8_t>(g),
                                                 static_cast<uint8_t>(b));
                }
            }
            break;
        }
    });
    return names;
}

std::optional<uint8_t> hexChannel(const std::string &s) {
    if (s.empty() || s.size() > 4)
        return std::nullopt;
    for (char c : s)
        if (!std::isxdigit(static_cast<unsigned char>(c)))
            return std::nullopt;
    unsigned long v = std::strtoul(s.c_str(), nullptr, 16);
    unsigned long max = (1ul << (4 * s.size())) - 1;
    return static_cast<uint8_t>(std::lround(v * 255.0 / max));
}

} // namespace

std::optional<Color> Color::parse(const std::string &spec_in) {
    std::string spec = trim(spec_in);
    if (spec.empty())
        return std::nullopt;

    if (spec[0] == '#') {
        std::string hex = spec.substr(1);
        size_t n = hex.size();
        if (n == 0 || n % 3 != 0 || n > 12)
            return std::nullopt;
        size_t w = n / 3;
        auto r = hexChannel(hex.substr(0, w));
        auto g = hexChannel(hex.substr(w, w));
        auto b = hexChannel(hex.substr(2 * w, w));
        if (!r || !g || !b)
            return std::nullopt;
        return Color::rgb(*r, *g, *b);
    }

    std::string lower = toLower(spec);
    if (lower.rfind("rgb:", 0) == 0) {
        auto parts = split(lower.substr(4), '/', false);
        if (parts.size() != 3)
            return std::nullopt;
        auto r = hexChannel(parts[0]), g = hexChannel(parts[1]), b = hexChannel(parts[2]);
        if (!r || !g || !b)
            return std::nullopt;
        return Color::rgb(*r, *g, *b);
    }
    if (lower.rfind("rgbi:", 0) == 0) {
        auto parts = split(lower.substr(5), '/', false);
        if (parts.size() != 3)
            return std::nullopt;
        uint8_t c[3];
        for (int i = 0; i < 3; ++i) {
            auto d = toDouble(parts[i]);
            if (!d || *d < 0 || *d > 1)
                return std::nullopt;
            c[i] = static_cast<uint8_t>(std::lround(*d * 255));
        }
        return Color::rgb(c[0], c[1], c[2]);
    }

    const auto &names = colorNames();
    auto it = names.find(normalizeName(spec));
    if (it != names.end())
        return it->second;
    return std::nullopt;
}

Color Color::brighter() const {
    // equivalent of FbTk::ColorLUT::BRIGHTER_8: c + (255 - c) / 8
    auto f = [](uint8_t c) { return static_cast<uint8_t>(c + (255 - c) / 8); };
    return {f(r), f(g), f(b), a};
}

Color Color::darker() const {
    auto f = [](uint8_t c) { return static_cast<uint8_t>((c * 3) / 4); };
    return {f(r), f(g), f(b), a};
}

} // namespace fbwl
