// Config.hh - the fluxbox "init" resource file.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "ResourceDB.hh"

#include <string>
#include <vector>

namespace fbwl {

class Config {
public:
    // Loads ~/.fluxbox/init (or the given file). Missing file is fine.
    bool load(const std::string &path);
    bool save() const;
    const std::string &path() const { return m_path; }
    std::string fluxboxDir() const; // directory of the init file

    std::string str(const std::string &name, const std::string &def = {}) const;
    int integer(const std::string &name, int def) const;
    bool boolean(const std::string &name, bool def) const;
    void set(const std::string &name, const std::string &value);

    // session.screen0.<name>
    std::string scr(const std::string &name, const std::string &def = {}) const {
        return str("session.screen0." + name, def);
    }
    int scrInt(const std::string &name, int def) const { return integer("session.screen0." + name, def); }
    bool scrBool(const std::string &name, bool def) const { return boolean("session.screen0." + name, def); }
    void setScr(const std::string &name, const std::string &value) { set("session.screen0." + name, value); }

    // paths, already ~-expanded and resolved relative to the init directory
    std::string pathOf(const std::string &name, const std::string &def) const;
    std::string keyFile() const { return pathOf("session.keyFile", "keys"); }
    std::string menuFile() const { return pathOf("session.menuFile", "menu"); }
    std::string appsFile() const { return pathOf("session.appsFile", "apps"); }
    std::string windowMenuFile() const { return pathOf("session.screen0.windowMenu", "windowmenu"); }
    std::string styleFile() const;
    std::string styleOverlay() const { return pathOf("session.styleOverlay", "overlay"); }

    std::vector<std::string> workspaceNames() const;

private:
    std::string m_path;
    ResourceDB m_db;
};

} // namespace fbwl
