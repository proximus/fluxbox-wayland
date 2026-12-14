// CommandParser.cc - parses fluxbox command strings.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "CommandParser.hh"
#include "StringUtil.hh"

#include <cctype>

namespace fbwl {

std::string ParsedCommand::str() const {
    std::string s = name;
    if (!args.empty())
        s += " " + args;
    for (const auto &c : children)
        s += " {" + c.str() + "}";
    return s;
}

std::vector<std::string> braceGroups(const std::string &text, std::string *rest) {
    std::vector<std::string> out;
    size_t pos = 0;
    while (true) {
        skipWs(text, pos);
        if (pos >= text.size() || text[pos] != '{')
            break;
        auto g = takeDelimited(text, pos, '{', '}');
        if (!g)
            break;
        out.push_back(trim(*g));
    }
    if (rest)
        *rest = trim(std::string_view(text).substr(std::min(pos, text.size())));
    return out;
}

namespace {

bool isCondition(const std::string &n) {
    return n == "matches" || n == "not" || n == "and" || n == "or" || n == "xor" ||
           n == "some" || n == "every";
}

std::optional<ParsedCommand> parseCondition(const std::string &text);

std::optional<ParsedCommand> parseNamed(const std::string &name, const std::string &args,
                                        bool condition_context) {
    ParsedCommand pc;
    pc.name = name;
    if (name == "macrocmd" || name == "togglecmd") {
        for (const auto &g : braceGroups(args))
            if (auto c = parseCommand(g))
                pc.children.push_back(*c);
        return pc;
    }
    if (name == "if" || name == "cond") {
        auto groups = braceGroups(args);
        if (groups.size() < 2)
            return std::nullopt;
        auto cond = parseCondition(groups[0]);
        if (!cond)
            return std::nullopt;
        pc.children.push_back(*cond);
        for (size_t i = 1; i < groups.size() && i < 3; ++i) {
            auto c = parseCommand(groups[i]);
            pc.children.push_back(c ? *c : ParsedCommand{});
        }
        return pc;
    }
    if (name == "delay") {
        std::string rest;
        auto groups = braceGroups(args, &rest);
        if (groups.empty())
            return std::nullopt;
        if (auto c = parseCommand(groups[0]))
            pc.children.push_back(*c);
        pc.args = rest;
        return pc;
    }
    if (name == "foreach" || name == "map") {
        auto groups = braceGroups(args);
        if (groups.empty())
            return std::nullopt;
        if (auto c = parseCommand(groups[0]))
            pc.children.push_back(*c);
        if (groups.size() > 1)
            if (auto c = parseCondition(groups[1]))
                pc.children.push_back(*c);
        return pc;
    }
    if (condition_context || isCondition(name)) {
        if (name == "and" || name == "or" || name == "xor") {
            for (const auto &g : braceGroups(args))
                if (auto c = parseCondition(g))
                    pc.children.push_back(*c);
            return pc;
        }
        if (name == "not" || name == "some" || name == "every") {
            std::string inner = trim(args);
            if (!inner.empty() && inner[0] == '{') {
                auto g = braceGroups(inner);
                inner = g.empty() ? "" : g[0];
            }
            if (auto c = parseCondition(inner))
                pc.children.push_back(*c);
            return pc;
        }
    }
    pc.args = args;
    return pc;
}

void splitNameArgs(const std::string &text, std::string &name, std::string &args) {
    std::string t = trim(text);
    if (!t.empty() && t[0] == ':')
        t = trim(t.substr(1));
    size_t i = 0;
    while (i < t.size() && !std::isspace(static_cast<unsigned char>(t[i])) && t[i] != '{' && t[i] != '(')
        ++i;
    name = toLower(t.substr(0, i));
    args = trim(std::string_view(t).substr(i));
}

std::optional<ParsedCommand> parseCondition(const std::string &text) {
    std::string name, args;
    splitNameArgs(text, name, args);
    if (name.empty()) {
        // a bare pattern "(name=xterm)" is shorthand for Matches
        if (!args.empty() && args[0] == '(')
            return ParsedCommand{"matches", args, {}};
        return std::nullopt;
    }
    return parseNamed(name, args, true);
}

} // namespace

std::optional<ParsedCommand> parseCommand(const std::string &text) {
    std::string name, args;
    splitNameArgs(text, name, args);
    if (name.empty())
        return std::nullopt;
    return parseNamed(name, args, false);
}

} // namespace fbwl
