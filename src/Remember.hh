// Remember.hh - applies the fluxbox "apps" file to new windows.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "AppsFile.hh"
#include "ClientPattern.hh"

#include <string>
#include <utility>
#include <vector>

namespace fbwl {

class Client;
class Server;
class Window;

class Remember {
public:
    explicit Remember(Server &s) : m_server(s) {}
    void load(const std::string &path);
    // the file read again if it has changed since (edited by hand): before
    // a new window is matched, the Remember menu shows or changes it (as
    // fluxbox' Remember::checkReload), no Reconfigure needed
    void checkReload();
    const std::vector<std::string> &startupCommands() const { return m_file.startup; }

    // A window this new client should be tabbed into ([group] rules), or null.
    Window *groupTarget(Client *c);
    // [Parent] {focused}: the parent for a window whose program names none
    // (the focused window, if it is the same program's), else nullptr
    Client *parentFor(Client *c);
    // Applies matching rules to a freshly created window.
    void apply(Client *c, Window *w);

    // The window menu's Remember... (fluxbox' Remember menu): what it
    // offers, in its order: the attribute and its label
    static const std::vector<std::pair<std::string, std::string>> &menuAttributes();
    // the entry of the apps file this client matches has the attribute
    bool remembers(Client *c, const std::string &attr) const;
    bool hasEntry(Client *c) const;
    // remembered: forgotten; else remembered with the window's value now.
    // The apps file is changed line by line and read again.
    void toggle(Client *c, Window *w, const std::string &attr);
    void forget(Client *c); // its entry out of the apps file
    // a window closes: with [Close] {yes} its remembered values are saved
    void clientClosing(Client *c, Window *w);

private:
    struct Rule {
        ClientPattern pattern;
        const AppRule *app;
        int matched = 0;
    };
    Rule *find(Client *c);
    int ruleIndex(Client *c) const; // the first entry that matches (its {N} not counted), -1: none
    std::string valueOf(Client *c, Window *w, const std::string &attr, std::string &arg) const;
    std::string entryPattern(Client *c) const; // (name=...) (class=...) [(role=...)]
    bool save(const std::string &text);        // the file written and read again
    std::string m_path;
    std::string m_stamp; // the file's when it was read (fileStamp)

    Server &m_server;
    AppsFile m_file;
    std::vector<Rule> m_rules;
};

} // namespace fbwl
