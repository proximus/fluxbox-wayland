// FocusProtection.hh - fluxbox' focus protection (apps file [FocusProtection],
// SetFocusProtection): Gain / Refuse decide whether a new window takes the
// focus, Deny refuses a window's own requests for it, Lock keeps it on a
// window while that has it. Combined with spaces or commas; None clears.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <string>

namespace fbwl {

namespace FocusProtect {
enum : unsigned { None = 0, Gain = 1, Refuse = 2, Deny = 4, Lock = 8 };
}

unsigned parseFocusProtection(const std::string &s);
std::string focusProtectionName(unsigned bits); // "gain,lock", "none"

} // namespace fbwl
