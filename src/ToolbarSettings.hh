// ToolbarSettings.hh - what the toolbar menu changes in a setting: the
// clock's 12/24 hour format (strftimeFormat) and iconbar.mode's pattern and
// its {static} {groups} options, like fluxbox' ClockTool and IconbarTool
// menus.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <string>
#include <vector>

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

// toolbar.tools: whether a tool is in the list (any case, spaces around
// the commas), and the list with it added or removed. Added it goes to its
// place in the default order (after the tools before it there, else
// first); the other tools keep their order.
bool toolsHas(const std::string &tools, const std::string &tool);
std::string toolsWith(const std::string &tools, const std::string &tool, bool on);
// toolbar.tools when the init file has none
inline constexpr const char *kDefaultToolbarTools =
    "prevworkspace, workspacename, nextworkspace, iconbar, systemtray, prevwindow, nextwindow, clock";
// the tools in their default order (the ones the toolbar knows)
const std::vector<std::string> &toolbarToolOrder();

// A number tool's text (toolbar.fpsFormat, toolbar.volumeFormat): each %d
// the number, %% a %, the rest as it is (not a printf format: any text is
// safe).
std::string formatNumber(const std::string &fmt, int fps);

} // namespace fbwl
