// Programs.hh - finding the programs fluxbox-wayland runs for the special
// keys (wpctl, pactl, ddcutil, a calculator, a screenshot tool).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <string>
#include <vector>

namespace fbwl {

// the program `name` in the directories of `path` (PATH), "" when none
std::string findProgram(const std::string &name, const char *path);
// the first of `names` that is there, "" when none
std::string firstProgram(const std::vector<std::string> &names, const char *path);

} // namespace fbwl
