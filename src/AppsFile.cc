// AppsFile.cc - parser for the fluxbox "apps" (remember) file.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "AppsFile.hh"
#include "StringUtil.hh"

namespace fbwl {

namespace {

// Collects consecutive (...) groups starting at pos into one pattern string.
std::string takePatterns(const std::string &s, size_t &pos) {
    std::string out;
    while (true) {
        skipWs(s, pos);
        if (pos >= s.size() || s[pos] != '(')
            break;
        size_t start = pos;
        if (!takeDelimited(s, pos, '(', ')'))
            break;
        if (!out.empty())
            out += ' ';
        out += s.substr(start, pos - start);
    }
    return out;
}

} // namespace

AppsFile parseApps(const std::string &text) {
    AppsFile res;
    size_t pos = 0;
    int lineno = 0;
    AppRule *cur = nullptr;
    int group = -1;
    bool in_group = false;
    int groupStart = 0;

    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos)
            end = text.size();
        std::string line = trim(std::string_view(text).substr(pos, end - pos));
        pos = end + 1;
        ++lineno;
        if (line.empty() || line[0] == '#')
            continue;
        if (line[0] != '[')
            continue;
        size_t e = line.find(']');
        if (e == std::string::npos)
            continue;
        std::string tag = toLower(trim(line.substr(1, e - 1)));
        size_t p = e + 1;

        if (tag == "app" || tag == "transient") {
            res.rules.emplace_back();
            cur = &res.rules.back();
            cur->line = lineno;
            cur->groupLine = in_group ? groupStart : 0;
            cur->transient = tag == "transient";
            cur->pattern = takePatterns(line, p);
            skipWs(line, p);
            if (p < line.size() && line[p] == '{') {
                if (auto v = takeDelimited(line, p, '{', '}'))
                    if (auto n = toInt(*v))
                        cur->count = *n;
            }
            cur->group = in_group ? group : -1;
            continue;
        }
        if (tag == "group") {
            in_group = true;
            groupStart = lineno;
            ++group;
            res.groupOptions.push_back(takePatterns(line, p));
            cur = nullptr;
            continue;
        }
        if (tag == "end") {
            if (in_group) {
                // properties listed in a group apply to every [app] of it
                std::vector<AppProperty> props;
                for (auto &r : res.rules)
                    if (r.group == group)
                        props.insert(props.end(), r.props.begin(), r.props.end());
                for (auto &r : res.rules)
                    if (r.group == group) {
                        r.props = props;
                        r.lineEnd = lineno;
                    }
                in_group = false;
            } else if (cur) {
                cur->lineEnd = lineno;
            }
            cur = nullptr;
            continue;
        }
        if (tag == "startup") {
            skipWs(line, p);
            if (p < line.size() && line[p] == '(')
                takePatterns(line, p); // (screen=N) is ignored
            skipWs(line, p);
            if (auto v = takeDelimited(line, p, '{', '}'))
                res.startup.push_back(trim(*v));
            continue;
        }
        if (!cur) {
            res.errors.push_back("line " + std::to_string(lineno) + ": property outside [app]");
            continue;
        }
        AppProperty prop;
        prop.name = tag;
        prop.line = lineno;
        skipWs(line, p);
        if (p < line.size() && line[p] == '(') {
            if (auto v = takeDelimited(line, p, '(', ')'))
                prop.arg = trim(*v);
        }
        skipWs(line, p);
        if (p < line.size() && line[p] == '{') {
            if (auto v = takeDelimited(line, p, '{', '}'))
                prop.value = trim(*v);
        }
        cur->props.push_back(std::move(prop));
    }
    // [app] inside a [group] without their own [end]
    return res;
}

} // namespace fbwl
