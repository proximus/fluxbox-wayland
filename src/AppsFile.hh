// AppsFile.hh - parser for the fluxbox "apps" (remember) file.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <map>
#include <string>
#include <vector>

namespace fbwl {

struct AppProperty {
    std::string name;  // lower case, e.g. "workspace", "dimensions"
    std::string arg;   // optional (...) argument, e.g. "CENTER" for [Position]
    std::string value; // {...} value
};

struct AppRule {
    std::string pattern;            // the raw "(name=x) (class=y)" text
    int count = 0;                  // {N} match limit after the pattern, 0 = unlimited
    std::vector<AppProperty> props;
    int group = -1;                 // index of the [group] this rule belongs to
    bool transient = false;         // [transient] rule
    int line = 0;

    const AppProperty *find(const std::string &name) const {
        for (const auto &p : props)
            if (p.name == name)
                return &p;
        return nullptr;
    }
};

struct AppsFile {
    std::vector<AppRule> rules;
    std::vector<std::string> startup; // [startup] {command}
    std::vector<std::string> groupOptions; // (workspace) etc per group index
    std::vector<std::string> errors;
};

AppsFile parseApps(const std::string &text);

} // namespace fbwl
