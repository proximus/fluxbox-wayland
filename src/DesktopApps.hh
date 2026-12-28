// DesktopApps.hh - the installed programs for the Applications menu, from
// their desktop entries (freedesktop Desktop Entry Specification), grouped
// by the main categories of the Menu Specification.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <functional>
#include <string>
#include <vector>

namespace fbwl {

struct DesktopApp {
    std::string id;       // the file name without .desktop, subdirectories joined with '-'
    std::string name;     // Name= in the user's language
    std::string command;  // the command line to run (sh), field codes done, a terminal for Terminal=true
    std::string icon;     // Icon=: an icon name or a file
    std::string category; // a key of appCategories(), "" for Other
    std::vector<std::string> categories; // Categories= (Calculator: the calculator key)
    std::vector<std::string> mimeTypes;  // MimeType= (a default application's fallback)
    // Wine's entries (applications/wine/Programs/...): their folders there,
    // for the Wine submenu (as Wine's own menu files nest them)
    std::vector<std::string> folders;
};

// What decides which entries show and how they run.
struct DesktopEnv {
    std::vector<std::string> desktops; // $XDG_CURRENT_DESKTOP, for OnlyShowIn/NotShowIn
    std::vector<std::string> locales;  // most specific first: sv_SE@euro, sv_SE, sv@euro, sv
    std::string terminal;              // runs Terminal=true programs: "<terminal> -e <command>"
    std::function<bool(const std::string &)> haveProgram; // TryExec: found (absolute or in $PATH)
};

// From the environment: XDG_CURRENT_DESKTOP, LC_ALL / LC_MESSAGES / LANG,
// FLUXBOX_TERMINAL (else x-terminal-emulator), PATH.
DesktopEnv currentDesktopEnv();

// The locale names to try for a value of LANG: "sv_SE.UTF-8@euro" gives
// sv_SE@euro, sv_SE, sv@euro, sv; "C" and "POSIX" none.
std::vector<std::string> localeNames(const std::string &lang);

// The main categories in menu order: key (as in Categories=) and label.
// AudioVideo also takes Audio and Video. Wine: Categories=Wine, and the
// entries Wine makes for Windows programs (they have no category).
const std::vector<std::pair<std::string, std::string>> &appCategories();

// The program an Exec= value runs: its first word (sh quoting), past env,
// env's options and NAME=VALUE words; "" without one. For
// `env WINEPREFIX="/a b" wine game.exe` that is wine.
std::string execProgram(const std::string &exec);

// One desktop entry (`file` its path, for %k). False when it is not for the
// menu: not an Application, no Name or Exec, Hidden, NoDisplay,
// OnlyShowIn/NotShowIn, a TryExec that is not there, or a program
// (execProgram) that is not installed (like GLib: a menu without programs
// that cannot start, e.g. Wine's entries once Wine is removed).
bool parseDesktopEntry(const std::string &text, const std::string &id, const DesktopEnv &env, DesktopApp &out,
                       const std::string &file = {});

// An Exec= value (its escapes already undone) as a command for sh: the
// field codes %f %F %u %U (no file to open) and the deprecated ones gone,
// %i the icon (--icon NAME), %c the name, %k the file, %% a %.
std::string execToCommand(const std::string &exec, const std::string &name, const std::string &icon,
                          const std::string &file);

// The programs of the applications directories (first wins for an id: a
// user's entry, also a hidden one, overrides the system's), sorted by
// name.
std::vector<DesktopApp> readApplications(const std::vector<std::string> &dirs, const DesktopEnv &env);

// Changes when a program is installed or removed: the directories' (and
// their subdirectories') modification times.
std::string applicationsSignature(const std::vector<std::string> &dirs);

// readApplications, read again when a directory changed
// (applicationsSignature): the Applications menu and OpenDefault.
const std::vector<DesktopApp> &cachedApplications(const std::vector<std::string> &dirs, const DesktopEnv &env);
// read again at the next cachedApplications (Reconfigure: an entry edited in
// place or a program removed changes no directory)
void forgetApplications();

} // namespace fbwl
