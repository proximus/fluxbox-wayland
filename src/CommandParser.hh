// CommandParser.hh - parses fluxbox command strings ("MacroCmd {Raise} {Focus}").
//
// The result is a syntax tree; Commands.cc turns it into executable actions.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace fbwl {

struct ParsedCommand {
    std::string name;  // lower case command name
    std::string args;  // raw argument text (trimmed), without parsed children
    std::vector<ParsedCommand> children;

    std::string str() const; // for debugging / tests
};

// Parses a single command. Returns nullopt for an empty string.
// Nested commands of MacroCmd, ToggleCmd, If, Cond, Delay, ForEach/Map and the
// boolean conditions (And, Or, Xor, Not, Some, Every) are parsed into
// `children`.
std::optional<ParsedCommand> parseCommand(const std::string &text);

// Splits "{a} {b {c}} {d}" into its top level brace groups.
std::vector<std::string> braceGroups(const std::string &text, std::string *rest = nullptr);

} // namespace fbwl
