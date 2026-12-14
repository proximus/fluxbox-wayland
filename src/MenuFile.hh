// MenuFile.hh - parser for fluxbox menu files (menu, windowmenu, includes).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <string>
#include <vector>

namespace fbwl {

struct MenuEntry {
    std::string tag;     // lower case tag without brackets: exec, submenu, ...
    std::string label;   // (...)
    std::string command; // {...}
    std::string icon;    // <...>
    std::string title;   // submenu title (the {...} part of [submenu])
    std::vector<MenuEntry> children;
    int line = 0;
};

struct MenuFile {
    std::string title;           // from [begin] (title)
    std::vector<MenuEntry> items;
    std::vector<std::string> errors;
    std::vector<std::string> files; // all files read (for auto reload)
};

// Parses `path`. [include] entries are expanded (files and directories).
MenuFile parseMenuFile(const std::string &path);
MenuFile parseMenuText(const std::string &text, const std::string &base_dir = {});

} // namespace fbwl
