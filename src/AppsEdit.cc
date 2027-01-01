// AppsEdit.cc - changing the fluxbox apps file line by line.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "AppsEdit.hh"
#include "AppsFile.hh"
#include "StringUtil.hh"

#include <map>
#include <vector>

namespace fbwl {

namespace {

struct Lines {
    std::vector<std::string> l;
    bool finalNewline = false;
};

// the lines as they are (split() trims them: the indentation would go)
Lines toLines(const std::string &text) {
    Lines r;
    r.finalNewline = !text.empty() && text.back() == '\n';
    std::string t = r.finalNewline ? text.substr(0, text.size() - 1) : text;
    if (text.empty())
        return r;
    size_t pos = 0;
    while (true) {
        size_t nl = t.find('\n', pos);
        r.l.push_back(t.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos));
        if (nl == std::string::npos)
            break;
        pos = nl + 1;
    }
    return r;
}

std::string fromLines(const Lines &r) {
    std::string out;
    for (size_t i = 0; i < r.l.size(); ++i)
        out += r.l[i] + (i + 1 < r.l.size() || r.finalNewline ? "\n" : "");
    return out;
}

// a rule that can be changed: its own [app] ... [end]
const AppRule *editable(const AppsFile &f, size_t rule) {
    if (rule >= f.rules.size())
        return nullptr;
    const AppRule &r = f.rules[rule];
    if (r.groupLine > 0 || r.lineEnd <= r.line)
        return nullptr;
    return &r;
}

} // namespace

std::string appsPropertyLine(const std::string &name, const std::string &arg, const std::string &value) {
    static const std::map<std::string, std::string> names = {
        {"workspace", "Workspace"},   {"jump", "Jump"},         {"head", "Head"},
        {"dimensions", "Dimensions"}, {"position", "Position"}, {"sticky", "Sticky"},
        {"deco", "Deco"},             {"shaded", "Shaded"},     {"minimized", "Minimized"},
        {"maximized", "Maximized"},   {"fullscreen", "Fullscreen"}, {"alpha", "Alpha"},
        {"layer", "Layer"},           {"close", "Close"},       {"tab", "Tab"},
        {"focusnewwindow", "FocusNewWindow"}, {"ignoresizehints", "IgnoreSizeHints"},
        {"focusprotection", "FocusProtection"}, {"contenttype", "ContentType"},
        {"roundcorners", "RoundCorners"}, {"parent", "Parent"},
    };
    auto it = names.find(toLower(name));
    std::string n = it != names.end() ? it->second : name;
    return "  [" + n + "]" + (arg.empty() ? "" : "\t(" + arg + ")") + "\t{" + value + "}";
}

std::string appsSetProperty(const std::string &text, size_t rule, const std::string &name, const std::string &arg,
                            const std::string &value) {
    AppsFile f = parseApps(text);
    const AppRule *r = editable(f, rule);
    if (!r)
        return text;
    Lines ls = toLines(text);
    std::string lname = toLower(name);
    std::vector<int> found;
    for (const AppProperty &p : r->props)
        if (p.name == lname && p.line > r->line && p.line < r->lineEnd)
            found.push_back(p.line);
    std::string line = appsPropertyLine(name, arg, value);
    if (found.empty()) {
        ls.l.insert(ls.l.begin() + (r->lineEnd - 1), line);
    } else {
        ls.l[found[0] - 1] = line;
        for (size_t i = found.size(); i-- > 1;) // the others, from the back
            ls.l.erase(ls.l.begin() + (found[i] - 1));
    }
    return fromLines(ls);
}

std::string appsRemoveProperty(const std::string &text, size_t rule, const std::string &name) {
    AppsFile f = parseApps(text);
    const AppRule *r = editable(f, rule);
    if (!r)
        return text;
    Lines ls = toLines(text);
    std::string lname = toLower(name);
    std::vector<int> found;
    for (const AppProperty &p : r->props)
        if (p.name == lname && p.line > r->line && p.line < r->lineEnd)
            found.push_back(p.line);
    for (size_t i = found.size(); i-- > 0;)
        ls.l.erase(ls.l.begin() + (found[i] - 1));
    return fromLines(ls);
}

std::string appsAddRule(const std::string &text, const std::string &pattern, int beforeLine, int &line) {
    Lines ls = toLines(text);
    if (ls.l.empty())
        ls.finalNewline = true;
    int at = beforeLine > 0 && beforeLine <= static_cast<int>(ls.l.size()) + 1 ? beforeLine - 1
                                                                             : static_cast<int>(ls.l.size());
    ls.l.insert(ls.l.begin() + at, {"[app] " + pattern, "[end]"});
    line = at + 1;
    return fromLines(ls);
}

std::string appsRemoveRule(const std::string &text, size_t rule) {
    AppsFile f = parseApps(text);
    const AppRule *r = editable(f, rule);
    if (!r)
        return text;
    Lines ls = toLines(text);
    ls.l.erase(ls.l.begin() + (r->line - 1), ls.l.begin() + r->lineEnd);
    return fromLines(ls);
}

std::string appsEscapePattern(const std::string &value) {
    std::string out;
    for (char c : value) {
        // ")" ends a pattern in the apps file ("\)" is a ")" there, which
        // the regex would take as syntax): "." matches it as any character
        if (c == ')') {
            out += '.';
            continue;
        }
        if (std::string(".^$|([]{}*+?\\").find(c) != std::string::npos)
            out += '\\';
        out += c;
    }
    return out;
}

} // namespace fbwl
