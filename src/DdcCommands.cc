// DdcCommands.cc - ddcutil's arguments and answers.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "DdcCommands.hh"

#include "StringUtil.hh"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace fbwl {

std::map<std::string, int> parseDdcDetect(const std::string &out) {
    // blocks: "Display 1", "   I2C bus:  /dev/i2c-2", "   DRM connector: card1-DP-1"
    std::map<std::string, int> buses;
    int bus = -1;
    std::istringstream in(out);
    std::string line;
    auto value = [](const std::string &l) { return trim(l.substr(l.find(':') + 1)); };
    while (std::getline(in, line)) {
        std::string t = trim(line);
        if (t.rfind("Display", 0) == 0 || t.rfind("Invalid display", 0) == 0) {
            bus = -1;
        } else if (t.rfind("I2C bus:", 0) == 0) {
            std::string v = value(t);
            size_t dash = v.rfind('-');
            bus = dash == std::string::npos ? -1 : std::atoi(v.c_str() + dash + 1);
        } else if (t.rfind("DRM connector:", 0) == 0 || t.rfind("DRM_connector:", 0) == 0) {
            std::string v = value(t);
            // card1-DP-1 -> DP-1
            if (v.rfind("card", 0) == 0) {
                size_t dash = v.find('-');
                if (dash != std::string::npos)
                    v = v.substr(dash + 1);
            }
            if (bus >= 0 && !v.empty())
                buses[v] = bus;
        }
    }
    return buses;
}

std::optional<DdcLevel> parseDdcGetvcp(const std::string &out) {
    // "VCP 10 C 80 100"
    size_t p = out.find("VCP ");
    if (p == std::string::npos)
        return std::nullopt;
    char code[8] = {}, kind[8] = {};
    DdcLevel l;
    if (std::sscanf(out.c_str() + p, "VCP %7s %7s %d %d", code, kind, &l.current, &l.max) != 4 || l.max <= 0 ||
        std::string(kind) != "C")
        return std::nullopt;
    return l;
}

std::vector<std::string> ddcDetectArgs() { return {"ddcutil", "detect", "--terse"}; }

std::vector<std::string> ddcGetBrightness(int bus) {
    return {"ddcutil", "--bus", std::to_string(bus), "getvcp", "10", "--terse"};
}

std::vector<std::string> ddcSetBrightness(int bus, int value) {
    return {"ddcutil", "--bus", std::to_string(bus), "--noverify", "setvcp", "10", std::to_string(value)};
}

int ddcPercent(const DdcLevel &l) {
    return l.max > 0 ? std::clamp(static_cast<int>(std::lround(l.current * 100.0 / l.max)), 0, 100) : 0;
}

int ddcValue(int percent, int max) {
    return std::clamp(static_cast<int>(std::lround(std::clamp(percent, 0, 100) * max / 100.0)), 0, max);
}

} // namespace fbwl
