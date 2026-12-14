// ForeignToplevel.hh - wlr-foreign-toplevel-management and
// ext-foreign-toplevel-list, so external taskbars (waybar, ...) work.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "Listener.hh"
#include "wlr.hh"

#include <map>
#include <memory>

namespace fbwl {

class Server;
class Window;

class ForeignToplevelManager {
public:
    explicit ForeignToplevelManager(Server &s);
    ~ForeignToplevelManager();
    void add(Window *w);
    void remove(Window *w);
    void update(Window *w); // title/app id/state changed

private:
    struct Handle;
    Server &m_server;
    wlr_foreign_toplevel_manager_v1 *m_wlr;
    wlr_ext_foreign_toplevel_list_v1 *m_ext;
    std::map<Window *, std::unique_ptr<Handle>> m_handles;
};

} // namespace fbwl
