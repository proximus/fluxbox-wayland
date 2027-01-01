// StringUtil.hh - small string helpers shared by the parsers.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <string>
#include <string_view>
#include <vector>
#include <optional>

namespace fbwl {

std::string toLower(std::string_view s);
std::string trim(std::string_view s);
bool iequals(std::string_view a, std::string_view b);
bool startsWithI(std::string_view s, std::string_view prefix);
std::vector<std::string> split(std::string_view s, char sep, bool skip_empty = true);
std::vector<std::string> splitWs(std::string_view s);

// Expands a leading "~" and $VAR / ${VAR} references.
std::string homeDir(); // $HOME, else the password database's
std::string expandPath(std::string_view path);
// the other way: a path under the home directory as "~/..." (files that are
// shared between computers with other user names); else unchanged
std::string homeRelative(std::string_view path, const std::string &home);

// Reads the text between the matching delimiters starting at `pos` (which
// must point at `open`). Nested pairs are honoured, a backslash escapes the
// next character. On success returns the content and moves `pos` past the
// closing delimiter.
std::optional<std::string> takeDelimited(std::string_view s, size_t &pos,
                                         char open, char close);

// Like fluxbox' menu parser (FbTk::getStringBetween without nesting): the
// first `close` not preceded by a backslash ends the text, "\)" is a
// literal ")" and other backslashes are kept. "(sympy (Python3\))" gives
// "sympy (Python3)".
std::optional<std::string> takeDelimitedFlat(std::string_view s, size_t &pos,
                                             char open, char close);

// Skip whitespace starting at pos.
void skipWs(std::string_view s, size_t &pos);

std::optional<int> toInt(std::string_view s);
std::optional<double> toDouble(std::string_view s);
bool toBool(std::string_view s, bool def = false);

std::string readFile(const std::string &path, bool *ok = nullptr);
bool fileExists(const std::string &path);
// a file's modification time and size ("-" when it is not there): it has
// changed since it was read when this is another
std::string fileStamp(const std::string &path);
bool isDirectory(const std::string &path);
std::vector<std::string> listDirectory(const std::string &path); // sorted, no dotfiles
std::string dirName(const std::string &path);
std::string baseName(const std::string &path);

} // namespace fbwl
