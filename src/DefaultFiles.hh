// DefaultFiles.hh - the files a new user gets in ~/.fluxbox: init, keys and
// menu (data/defaults, built in). Like fluxbox, which writes its default
// files there when it starts and they are missing; they are also what
// applies when a file cannot be read.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <string>
#include <vector>

namespace fbwl {

// The names of the default files, in the order they are written.
const std::vector<std::string> &defaultFileNames();

// The text of default file `name` ("init", "keys", "menu"), "" for another
// name. @FBWL_DATADIR@ (the menu's styles) becomes `datadir`.
std::string defaultFileText(const std::string &name, const std::string &datadir = FBWL_DATADIR);

// Writes each default file that does not exist into `dir` (made if
// missing): never over a file that is there, also not over a dangling
// symlink. Returns the names written; `error` the first failure.
std::vector<std::string> installDefaultFiles(const std::string &dir, std::string *error = nullptr,
                                             const std::string &datadir = FBWL_DATADIR);

} // namespace fbwl
