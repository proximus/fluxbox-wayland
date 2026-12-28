// Commands.hh - executable fluxbox commands (keys file, menus, remote).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "CommandParser.hh"
#include "KeysParser.hh"

#include <memory>
#include <string>
#include <vector>

namespace fbwl {

class Client;
class Server;
class Window;

struct CmdContext {
    Window *win = nullptr;    // target window (under the mouse for mouse bindings)
    Client *client = nullptr; // target tab, when clicked on a tab
    bool fromMouse = false;
    bool fromKeyboard = false;
    int button = 0;
    unsigned context = 0;
    double x = 0, y = 0;      // cursor position in layout coordinates
    uint32_t edges = 0;       // for StartResizing from a border
};

class Command {
public:
    virtual ~Command() = default;
    virtual void execute(Server &s, CmdContext &ctx) = 0;
    // run again while its key is held (SetVolume, SetBrightness), at the
    // keyboard's repeat rate; other bindings run once per press
    virtual bool repeatable() const { return false; }
};

class Condition {
public:
    virtual ~Condition() = default;
    virtual bool eval(Server &s, CmdContext &ctx) = 0;
};

// Builds a command from its text, or nullptr when unknown (logged).
std::unique_ptr<Command> buildCommand(Server &s, const std::string &text);
std::unique_ptr<Command> buildCommand(Server &s, const ParsedCommand &pc);
bool isKnownCommand(const std::string &name);
std::vector<std::string> commandNames(); // lower case, sorted (CommandDialog's completion)

} // namespace fbwl
