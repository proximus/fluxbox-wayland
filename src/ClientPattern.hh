// ClientPattern.hh - fluxbox client patterns: "(name=xterm) (workspace=[current])".
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <regex>
#include <string>
#include <vector>

namespace fbwl {

class Client;
class Server;
class Window;

class ClientPattern {
public:
    ClientPattern() = default;
    explicit ClientPattern(const std::string &text) { parse(text); }
    bool parse(const std::string &text);

    // Matches against the window (and optionally a specific client of it).
    // anyWorkspace: the workspace terms do not count (a window that wants
    // attention on another workspace still has its iconbar button)
    bool matches(const Window *w, const Client *c = nullptr, bool anyWorkspace = false) const;
    bool matchesClient(const Server &s, const Client *c) const; // before a window exists
    bool empty() const { return m_terms.empty(); }
    const std::string &text() const { return m_text; }
    // a pattern that could not be read: the column (0 = its first
    // character) of the "(" that is not closed, 0 with no term; -1: read
    int errorColumn() const { return m_errorCol; }

private:
    struct Term {
        std::string prop;  // lower case
        std::string value; // raw value
        bool negate = false;
        bool special = false; // [current] / [mouse]
        std::regex re;
    };
    std::string property(const Server &s, const Window *w, const Client *c, const Term &t) const;
    bool matchTerm(const Server &s, const Window *w, const Client *c, const Term &t) const;

    std::vector<Term> m_terms;
    std::string m_text;
    int m_errorCol = -1;
};

} // namespace fbwl
