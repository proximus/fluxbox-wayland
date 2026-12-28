// Mpris.hh - the media keys' commands (MediaPlayPause, MediaNext,
// MediaPrevious, MediaStop) to a media player over MPRIS: on its own
// session bus connection; the players asked for their state (each at most
// half a second), the command sent to the one chooseMediaPlayer picks.
// FBWL_MPRIS=0: off (the tests' compositors, unless MPRIS=1).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "MediaPlayers.hh"

#include <memory>
#include <string>
#include <systemd/sd-bus.h>
#include <vector>

namespace fbwl {

class Server;
class UserBus;
struct QueryCtx;

class Mpris {
public:
    enum class Command { PlayPause, Next, Previous, Stop };
    explicit Mpris(Server &s);
    ~Mpris();
    Mpris(const Mpris &) = delete;
    Mpris &operator=(const Mpris &) = delete;

    void send(Command c);

private:
    struct Query; // one key press: the players and their answers
    friend struct MprisCallbacks;
    friend struct QueryCtx;
    void ask(const std::shared_ptr<Query> &q, size_t i);
    void answered(const std::shared_ptr<Query> &q);

    Server &m_server;
    std::unique_ptr<UserBus> m_conn;
    sd_bus *m_bus = nullptr;
    sd_bus_slot *m_changed = nullptr; // PropertiesChanged of the players
    std::string m_lastPlaying;        // the owner seen playing last
    bool m_saidNone = false;
};

} // namespace fbwl
