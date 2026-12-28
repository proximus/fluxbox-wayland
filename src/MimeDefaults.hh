// MimeDefaults.hh - the user's default applications (freedesktop "MIME
// Applications Associations"): which program opens web links, mail
// links, folders. For OpenDefault (the browser, mail and file manager
// keys) and the calculator key (Categories=Calculator).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "DesktopApps.hh"

#include <string>
#include <vector>

namespace fbwl {

struct MimeEnv {
    std::string configHome, dataHome;                // $XDG_CONFIG_HOME, $XDG_DATA_HOME
    std::vector<std::string> configDirs, dataDirs;   // $XDG_CONFIG_DIRS, $XDG_DATA_DIRS
    std::vector<std::string> desktops;               // $XDG_CURRENT_DESKTOP, lower case
};
MimeEnv currentMimeEnv();

// The files to read, the most important first: per directory (config home,
// config dirs, data home/applications, data dirs/applications) the
// desktop's own (gnome-mimeapps.list) before mimeapps.list; then the old
// defaults.list of the data dirs.
std::vector<std::string> mimeappsFiles(const MimeEnv &e);
// The desktop ids [Default Applications] of one file names for `type`.
std::vector<std::string> mimeappsDefaults(const std::string &text, const std::string &type);

// The program for `types` (tried in order): the first default (over the
// files' texts, in order) that is installed; else an installed program
// whose MimeType= has it; nullptr when none.
const DesktopApp *defaultAppFor(const std::vector<std::string> &types, const std::vector<std::string> &fileTexts,
                                const std::vector<DesktopApp> &apps);
// The first installed program (by name) with `category` in Categories=.
const DesktopApp *appWithCategory(const std::string &category, const std::vector<DesktopApp> &apps);

// OpenDefault's kinds: browser, mail, files; their MIME types ("" unknown)
std::vector<std::string> defaultKindTypes(const std::string &kind);

} // namespace fbwl
