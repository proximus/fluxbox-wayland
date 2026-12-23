// FocusProtection.cc - fluxbox' focus protection values.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "FocusProtection.hh"

#include "StringUtil.hh"

namespace fbwl {

unsigned parseFocusProtection(const std::string &s) {
    std::string v = toLower(s);
    for (char &c : v)
        if (c == ',')
            c = ' ';
    unsigned bits = 0;
    for (const std::string &t : splitWs(v)) {
        if (t == "gain")
            bits = (bits | FocusProtect::Gain) & ~FocusProtect::Refuse;
        else if (t == "refuse")
            bits = (bits | FocusProtect::Refuse) & ~FocusProtect::Gain;
        else if (t == "deny")
            bits |= FocusProtect::Deny;
        else if (t == "lock")
            bits |= FocusProtect::Lock;
        else if (t == "none")
            bits = 0;
    }
    return bits;
}

std::string focusProtectionName(unsigned bits) {
    std::string out;
    for (auto [b, n] : {std::pair{FocusProtect::Gain, "gain"}, {FocusProtect::Refuse, "refuse"},
                        {FocusProtect::Deny, "deny"}, {FocusProtect::Lock, "lock"}})
        if (bits & b)
            out += (out.empty() ? "" : ",") + std::string(n);
    return out.empty() ? "none" : out;
}

} // namespace fbwl
