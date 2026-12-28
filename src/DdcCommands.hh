// DdcCommands.hh - the brightness of external monitors over DDC/CI, with
// ddcutil: which I2C bus a monitor (its DRM connector, the output's name)
// is on, the arguments to read and set the brightness (VCP code 0x10) and
// how ddcutil's answers read (--terse).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace fbwl {

// "ddcutil detect --terse": output name (DP-1, from "card1-DP-1") -> its bus
std::map<std::string, int> parseDdcDetect(const std::string &out);

struct DdcLevel {
    int current = 0, max = 100;
};
// "VCP 10 C 80 100"
std::optional<DdcLevel> parseDdcGetvcp(const std::string &out);

std::vector<std::string> ddcDetectArgs();
std::vector<std::string> ddcGetBrightness(int bus);
std::vector<std::string> ddcSetBrightness(int bus, int value);

// percent of a level, and the level of a percent (rounded, within 0..max)
int ddcPercent(const DdcLevel &l);
int ddcValue(int percent, int max);

} // namespace fbwl
