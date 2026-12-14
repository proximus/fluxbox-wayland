// Remember.hh - applies the fluxbox "apps" file to new windows.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "AppsFile.hh"
#include "ClientPattern.hh"

#include <string>
#include <vector>

namespace fbwl {

class Client;
class Server;
class Window;

class Remember {
public:
    explicit Remember(Server &s) : m_server(s) {}
    void load(const std::string &path);
    const std::vector<std::string> &startupCommands() const { return m_file.startup; }

    // A window this new client should be tabbed into ([group] rules), or null.
    Window *groupTarget(Client *c);
    // Applies matching rules to a freshly created window.
    void apply(Client *c, Window *w);

private:
    struct Rule {
        ClientPattern pattern;
        const AppRule *app;
        int matched = 0;
    };
    Rule *find(Client *c);

    Server &m_server;
    AppsFile m_file;
    std::vector<Rule> m_rules;
};

} // namespace fbwl
