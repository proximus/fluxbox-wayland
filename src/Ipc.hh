// Ipc.hh - fluxbox-remote over a unix socket.
//
// fluxbox' fluxbox-remote sets an X property; on wayland a unix socket at
// $XDG_RUNTIME_DIR/fluxbox-wayland.$WAYLAND_DISPLAY.sock is used instead
// (also exported as FLUXBOX_SOCKET). Each connection sends one command line
// and receives a reply. Besides all fluxbox commands a few queries exist:
//   _windows     list windows (id, workspace, state, geometry, app id, title)
//   _workspace   current workspace and names
//   _outputs     outputs and their geometry
//   _ping        replies "pong"
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <string>
#include <wayland-server-core.h>

namespace fbwl {

class Server;

class Ipc {
public:
    explicit Ipc(Server &s) : m_server(s) {}
    ~Ipc();
    bool start(const std::string &path);
    const std::string &path() const { return m_path; }

private:
    static int onAccept(int fd, uint32_t mask, void *data);
    static int onReadable(int fd, uint32_t mask, void *data);
    std::string handle(const std::string &line);

    Server &m_server;
    std::string m_path;
    int m_fd = -1;
    wl_event_source *m_source = nullptr;
};

} // namespace fbwl
