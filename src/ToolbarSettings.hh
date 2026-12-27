// ToolbarSettings.hh - what the toolbar menu changes in a setting: the
// clock's 12/24 hour format (strftimeFormat) and iconbar.mode's pattern and
// its {static} {groups} options, like fluxbox' ClockTool and IconbarTool
// menus.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <string>

namespace fbwl {

// A 12 hour clock: %I, %l or %r (fluxbox' "Clock: 12h").
bool clockIs12h(const std::string &fmt);
// %H -> %I, %k -> %l, %T -> %r, and " %p" at the end when there is no AM/PM.
std::string clock12h(const std::string &fmt);
// %I -> %H, %l -> %k, %r -> %T, %p and %P (and a space before them) gone.
std::string clock24h(const std::string &fmt);

// iconbar.mode: the pattern after the {options}, lower case, spaces
// collapsed ("" is all windows, "none" no buttons).
std::string iconbarPattern(const std::string &mode);
// whether an option ("static", "groups") is in the braces
bool iconbarOption(const std::string &mode, const std::string &option);
// the mode with another pattern, the options kept
std::string iconbarWithPattern(const std::string &mode, const std::string &pattern);
// the mode with an option on or off, the pattern kept
std::string iconbarWithOption(const std::string &mode, const std::string &option, bool on);

// The fps tool's text (toolbar.fpsFormat): each %d the number, %% a %,
// the rest as it is (not a printf format: any text is safe).
std::string formatFps(const std::string &fmt, int fps);

} // namespace fbwl
