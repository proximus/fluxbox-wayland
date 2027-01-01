// Config.hh - the fluxbox "init" resource file.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "ResourceDB.hh"

#include <cstdint>
#include <string>
#include <vector>

namespace fbwl {

// Sets one resource in a file of them (init-wayland, the style overlay):
// its line changed (a later one with the same name commented out), or added
// at the end; every other line and comment kept. A new file starts with
// `header`. Written to a temporary file and renamed: never half written.
bool setFileResource(const std::string &path, const std::string &name, const std::string &value,
                     const std::string &header);
// Takes a resource's lines out of such a file, the rest kept (no file, or
// not in it: nothing written).
bool removeFileResource(const std::string &path, const std::string &name);

class Config {
public:
    // Loads ~/.fluxbox/init (or the given file) and, on top of it, the
    // Wayland-only ~/.fluxbox/init-wayland next to it. Missing files are fine.
    //
    // init is shared with X11 fluxbox, which rewrites it and drops lines it
    // does not know. Settings only fluxbox-wayland understands (and Wayland
    // specific overrides of shared ones) therefore live in init-wayland.
    // X11 fluxbox never touches it; we only change single lines of it
    // (setWayland), everything else in the file is kept as it is.
    bool load(const std::string &path);
    bool save() const; // writes init only
    // set a value in init-wayland and write that line to the file
    bool setWayland(const std::string &name, const std::string &value);
    std::string waylandPath() const { return m_waylandPath; }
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

    // goes up with every change (load, set, setWayland): what is worked out
    // from the settings is kept until it differs (an output's adaptive sync
    // mode, asked for at every frame)
    uint64_t generation() const { return m_generation; }

private:
    uint64_t m_generation = 0;
    std::string m_path;
    std::string m_waylandPath;
    ResourceDB m_db;      // init
    ResourceDB m_wayland; // init-wayland (takes precedence)
};

} // namespace fbwl
