// Color.hh - X11 compatible color specifications.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace fbwl {

struct Color {
    // 0..255 per channel, like fluxbox' internal representation
    uint8_t r = 0, g = 0, b = 0, a = 255;

    static std::optional<Color> parse(const std::string &spec);
    static Color rgb(uint8_t r, uint8_t g, uint8_t b) { return {r, g, b, 255}; }

    double rf() const { return r / 255.0; }
    double gf() const { return g / 255.0; }
    double bf() const { return b / 255.0; }
    double af() const { return a / 255.0; }

    // fluxbox' bevel colors
    Color brighter() const; // BRIGHTER_8 lookup equivalent
    Color darker() const;   // 0.75 multiplier

    bool operator==(const Color &o) const = default;
};

} // namespace fbwl
