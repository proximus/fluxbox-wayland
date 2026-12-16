// MenuFile.cc - parser for fluxbox menu files.
//
// Syntax:  [tag] (label) {command} <icon>
// with [submenu] ... [end] nesting and [include] (file-or-directory).
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "MenuFile.hh"
#include "StringUtil.hh"

namespace fbwl {

namespace {

struct Line {
    std::string tag, label, command, icon;
    bool has_label = false;
    int no = 0;
};

bool parseLine(const std::string &raw, Line &out) {
    size_t pos = 0;
    std::string s = raw;
    skipWs(s, pos);
    if (pos >= s.size() || s[pos] == '#')
        return false;
    if (s[pos] != '[')
        return false;
    size_t e = s.find(']', pos);
    if (e == std::string::npos)
        return false;
    out.tag = toLower(trim(std::string_view(s).substr(pos + 1, e - pos - 1)));
    pos = e + 1;
    // the three optional fields can come in any order, each only once
    for (int n = 0; n < 3; ++n) {
        skipWs(s, pos);
        if (pos >= s.size())
            break;
        if (s[pos] == '(' && !out.has_label) {
            if (auto v = takeDelimitedFlat(s, pos, '(', ')')) {
                out.label = *v;
                out.has_label = true;
                continue;
            }
        } else if (s[pos] == '{' && out.command.empty()) {
            if (auto v = takeDelimitedFlat(s, pos, '{', '}')) {
                out.command = *v;
                if (out.command.empty())
                    out.command = std::string(); // "{}" explicit empty
                continue;
            }
        } else if (s[pos] == '<' && out.icon.empty()) {
            if (auto v = takeDelimitedFlat(s, pos, '<', '>')) {
                out.icon = expandPath(*v);
                continue;
            }
        }
        break;
    }
    return true;
}

class Parser {
public:
    MenuFile result;

    void parseFile(const std::string &path, std::vector<MenuEntry> &into, bool top, int depth) {
        if (depth > 16) {
            result.errors.push_back("include depth exceeded at " + path);
            return;
        }
        bool ok = false;
        std::string text = readFile(path, &ok);
        if (!ok) {
            result.errors.push_back("cannot read " + path);
            return;
        }
        result.files.push_back(path);
        parse(text, dirName(path), into, top, depth);
    }

    void parse(const std::string &text, const std::string &base, std::vector<MenuEntry> &into,
               bool top, int depth) {
        std::vector<Line> lines;
        size_t pos = 0;
        int no = 0;
        while (pos < text.size()) {
            size_t end = text.find('\n', pos);
            if (end == std::string::npos)
                end = text.size();
            Line l;
            l.no = ++no;
            if (parseLine(text.substr(pos, end - pos), l))
                lines.push_back(std::move(l));
            pos = end + 1;
        }
        size_t i = 0;
        // An included file may or may not have its own [begin]...[end].
        if (i < lines.size() && lines[i].tag == "begin") {
            if (top)
                result.title = lines[i].label;
            ++i;
        }
        parseItems(lines, i, base, into, depth);
    }

    void parseItems(const std::vector<Line> &lines, size_t &i, const std::string &base,
                    std::vector<MenuEntry> &into, int depth) {
        while (i < lines.size()) {
            const Line &l = lines[i++];
            if (l.tag == "end")
                return;
            if (l.tag == "encoding" || l.tag == "endencoding")
                continue;
            if (l.tag == "include") {
                std::string p = expandPath(l.label.empty() ? l.command : l.label);
                if (!p.empty() && p[0] != '/')
                    p = base + "/" + p;
                if (isDirectory(p)) {
                    for (const auto &f : listDirectory(p))
                        if (!isDirectory(p + "/" + f))
                            parseFile(p + "/" + f, into, false, depth + 1);
                } else {
                    parseFile(p, into, false, depth + 1);
                }
                continue;
            }
            MenuEntry e;
            e.tag = l.tag;
            e.label = l.label;
            e.command = l.command;
            e.icon = l.icon;
            e.line = l.no;
            if (l.tag == "submenu") {
                e.title = l.command.empty() ? l.label : l.command;
                e.command.clear();
                parseItems(lines, i, base, e.children, depth);
            } else if (l.tag == "begin") {
                // stray [begin] inside: treat like a submenu
                e.tag = "submenu";
                e.title = e.label;
                parseItems(lines, i, base, e.children, depth);
            }
            into.push_back(std::move(e));
        }
    }
};

} // namespace

MenuFile parseMenuFile(const std::string &path) {
    Parser p;
    p.parseFile(expandPath(path), p.result.items, true, 0);
    return std::move(p.result);
}

MenuFile parseMenuText(const std::string &text, const std::string &base_dir) {
    Parser p;
    p.parse(text, base_dir.empty() ? "." : base_dir, p.result.items, true, 0);
    return std::move(p.result);
}

} // namespace fbwl
