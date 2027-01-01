// Trace.cc - debugging traces by category.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Trace.hh"

#include <algorithm>
#include <cctype>

namespace fbwl {

unsigned g_traceMask = 0;

namespace {

struct Category {
    const char *name;
    TraceCategory cat;
};
constexpr Category kCategories[] = {
    {"x11", TraceCategory::X11},
    {"xdg", TraceCategory::Xdg},
    {"grab", TraceCategory::Grab},
    {"sync", TraceCategory::Sync},
    {"frame", TraceCategory::Frame},
    {"focus", TraceCategory::Focus},
    {"place", TraceCategory::Place},
};

unsigned allCategories() {
    unsigned m = 0;
    for (const Category &c : kCategories)
        m |= static_cast<unsigned>(c.cat);
    return m;
}

} // namespace

TraceSpec parseTraceSpec(const std::string &spec) {
    TraceSpec t;
    std::string word;
    auto take = [&] {
        if (word.empty())
            return;
        if (word == "all") {
            t.mask |= allCategories();
        } else {
            auto it = std::find_if(std::begin(kCategories), std::end(kCategories),
                                   [&](const Category &c) { return word == c.name; });
            if (it != std::end(kCategories))
                t.mask |= static_cast<unsigned>(it->cat);
            else
                t.unknown.push_back(word);
        }
        word.clear();
    };
    for (char ch : spec) {
        if (ch == ',' || std::isspace(static_cast<unsigned char>(ch)))
            take();
        else
            word += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    take();
    return t;
}

TraceSpec traceSpecFromEnv(const char *trace, const char *traceX11) {
    TraceSpec t = parseTraceSpec(trace ? trace : "");
    if (traceX11 && *traceX11 && std::string(traceX11) != "0")
        t.mask |= static_cast<unsigned>(TraceCategory::X11) | static_cast<unsigned>(TraceCategory::Grab);
    return t;
}

std::string traceCategoryNames() {
    std::string s;
    for (const Category &c : kCategories)
        s += (s.empty() ? "" : ", ") + std::string(c.name);
    return s;
}

std::string traceMaskNames(unsigned mask) {
    std::string s;
    for (const Category &c : kCategories)
        if (mask & static_cast<unsigned>(c.cat))
            s += (s.empty() ? "" : " ") + std::string(c.name);
    return s;
}

void setTraceMask(unsigned mask) { g_traceMask = mask; }

} // namespace fbwl
