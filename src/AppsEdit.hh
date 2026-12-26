// AppsEdit.hh - changing the fluxbox apps file the way the window menu's
// Remember... does, line by line: only the lines of the entry concerned
// change, comments, groups and the other entries stay as they are (fluxbox
// writes the whole file again and loses them).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <string>

namespace fbwl {

// "  [Position]\t(UPPERLEFT)\t{10 20}": the name as fluxbox writes it
std::string appsPropertyLine(const std::string &name, const std::string &arg, const std::string &value);

// Rule `rule` (an index of parseApps' rules) with property `name` set: its
// line replaced (duplicates removed), else added before the rule's [end].
// The rule must have its own [end] (not an [app] in a [group]).
std::string appsSetProperty(const std::string &text, size_t rule, const std::string &name, const std::string &arg,
                            const std::string &value);
// Rule `rule` without property `name`.
std::string appsRemoveProperty(const std::string &text, size_t rule, const std::string &name);
// A new [app] PATTERN ... [end] before line `beforeLine` (1 the first; 0 at
// the end). `line` is set to its [app] line in the new text.
std::string appsAddRule(const std::string &text, const std::string &pattern, int beforeLine, int &line);
// Without rule `rule` (its lines from [app] to [end]).
std::string appsRemoveRule(const std::string &text, size_t rule);

// A pattern value with what would be regex syntax escaped (org.gnome.Nautilus
// -> org\.gnome\.Nautilus); a ) as . (any character)
std::string appsEscapePattern(const std::string &value);

} // namespace fbwl
