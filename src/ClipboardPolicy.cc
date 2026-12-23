// ClipboardPolicy.cc - which of a selection's types are kept.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "ClipboardPolicy.hh"

#include <algorithm>

namespace fbwl {

namespace {
bool startsWith(const std::string &s, const char *p) { return s.rfind(p, 0) == 0; }
bool isText(const std::string &t) {
    return startsWith(t, "text/") || t == "UTF8_STRING" || t == "STRING" || t == "TEXT" || t == "COMPOUND_TEXT";
}
} // namespace

bool clipboardIsSecret(const std::vector<std::string> &offered) {
    return std::find(offered.begin(), offered.end(), "x-kde-passwordManagerHint") != offered.end();
}

std::vector<std::string> clipboardTypesToKeep(const std::vector<std::string> &offered, bool primary) {
    std::vector<std::string> out;
    if (clipboardIsSecret(offered))
        return out;
    std::string image;
    if (!primary) {
        if (std::find(offered.begin(), offered.end(), "image/png") != offered.end())
            image = "image/png";
        else
            for (const auto &t : offered)
                if (startsWith(t, "image/")) {
                    image = t;
                    break;
                }
    }
    for (const auto &t : offered)
        if ((isText(t) || (!image.empty() && t == image)) &&
            std::find(out.begin(), out.end(), t) == out.end())
            out.push_back(t);
    return out;
}

} // namespace fbwl
