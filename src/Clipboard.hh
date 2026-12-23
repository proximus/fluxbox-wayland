// Clipboard.hh - what was copied outlives the program it came from: a copy
// of the selection is read when a program copies, and offered by the
// compositor when the selection becomes empty (the program quit, X11's
// owner went away, or it was cleared). Not for passwords. The primary
// selection (middle click) too with session.clipboard.primary.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "ClipboardPolicy.hh"

#include <memory>
#include <string>

namespace fbwl {

class Server;

class Clipboard {
public:
    explicit Clipboard(Server &s);
    ~Clipboard();
    Clipboard(const Clipboard &) = delete;
    Clipboard &operator=(const Clipboard &) = delete;

    void reconfigure();          // session.clipboard.*
    std::string describe() const; // for the _clipboard test command

    struct Slot;

private:
    Server &m_server;
    ClipboardSettings m_cfg;
    std::unique_ptr<Slot> m_clipboard, m_primary;
};

} // namespace fbwl
