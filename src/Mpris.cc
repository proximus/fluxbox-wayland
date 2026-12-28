// Mpris.cc - the media keys over MPRIS.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Mpris.hh"

#include "UserBus.hh"
#include "wlr.hh"

#include "Server.hh"

#include <cstring>

namespace fbwl {

namespace {
constexpr const char *kPrefix = "org.mpris.MediaPlayer2.";
constexpr const char *kPath = "/org/mpris/MediaPlayer2";
constexpr const char *kPlayer = "org.mpris.MediaPlayer2.Player";
constexpr uint64_t kAnswerUsec = 500 * 1000; // a player that does not answer in time is left out

const char *methodName(Mpris::Command c) {
    switch (c) {
    case Mpris::Command::PlayPause: return "PlayPause";
    case Mpris::Command::Next: return "Next";
    case Mpris::Command::Previous: return "Previous";
    case Mpris::Command::Stop: return "Stop";
    }
    return "PlayPause";
}
} // namespace

struct Mpris::Query {
    Mpris *mpris;
    Command cmd;
    std::vector<MediaPlayer> players;
    size_t waiting = 0;
};

// an answer's context: the query it belongs to (freed with its slot, also
// when the connection closes first)
struct QueryCtx {
    std::shared_ptr<Mpris::Query> q;
    size_t index = 0;
};

struct MprisCallbacks {
    static void destroy(void *p) { delete static_cast<QueryCtx *>(p); }
    // ListNames: the players
    static int names(sd_bus_message *m, void *d, sd_bus_error *) {
        auto *ctx = static_cast<QueryCtx *>(d);
        auto q = ctx->q;
        if (sd_bus_message_is_method_error(m, nullptr))
            return 0;
        if (sd_bus_message_enter_container(m, 'a', "s") < 0)
            return 0;
        const char *n = nullptr;
        while (sd_bus_message_read(m, "s", &n) > 0)
            if (n && strncmp(n, kPrefix, strlen(kPrefix)) == 0)
                q->players.push_back({n, "", ""});
        sd_bus_message_exit_container(m);
        q->waiting = q->players.size();
        if (q->players.empty()) {
            q->mpris->answered(q);
            return 0;
        }
        for (size_t i = 0; i < q->players.size(); ++i)
            q->mpris->ask(q, i);
        return 0;
    }
    // Get PlaybackStatus: one player's answer (or its error, a timeout)
    static int status(sd_bus_message *m, void *d, sd_bus_error *) {
        auto *ctx = static_cast<QueryCtx *>(d);
        auto q = ctx->q;
        MediaPlayer &p = q->players[ctx->index];
        if (!sd_bus_message_is_method_error(m, nullptr)) {
            const char *st = nullptr;
            if (sd_bus_message_read(m, "v", "s", &st) >= 0 && st) {
                p.status = st;
                if (const char *owner = sd_bus_message_get_sender(m))
                    p.owner = owner;
            }
        }
        if (--q->waiting == 0)
            q->mpris->answered(q);
        return 0;
    }
    // a player's PlaybackStatus changed: remember the one that plays
    static int changed(sd_bus_message *m, void *d, sd_bus_error *) {
        auto *self = static_cast<Mpris *>(d);
        const char *iface = nullptr;
        if (sd_bus_message_read(m, "s", &iface) < 0 || !iface || strcmp(iface, kPlayer) != 0)
            return 0;
        if (sd_bus_message_enter_container(m, 'a', "{sv}") < 0)
            return 0;
        while (sd_bus_message_enter_container(m, 'e', "sv") > 0) {
            const char *key = nullptr;
            sd_bus_message_read(m, "s", &key);
            if (key && strcmp(key, "PlaybackStatus") == 0) {
                const char *st = nullptr;
                if (sd_bus_message_read(m, "v", "s", &st) >= 0 && st && strcmp(st, "Playing") == 0)
                    if (const char *sender = sd_bus_message_get_sender(m))
                        self->m_lastPlaying = sender;
            } else {
                sd_bus_message_skip(m, "v");
            }
            sd_bus_message_exit_container(m);
        }
        sd_bus_message_exit_container(m);
        return 0;
    }
};

// an async call with a QueryCtx (its slot floating: the bus owns it, and
// frees the context with it)
static bool callWithCtx(sd_bus *bus, sd_bus_message *msg, sd_bus_message_handler_t cb, QueryCtx *ctx, uint64_t usec) {
    sd_bus_slot *slot = nullptr;
    int r = sd_bus_call_async(bus, &slot, msg, cb, ctx, usec);
    sd_bus_message_unref(msg);
    if (r < 0) {
        delete ctx;
        return false;
    }
    sd_bus_slot_set_destroy_callback(slot, MprisCallbacks::destroy);
    sd_bus_slot_set_floating(slot, 1);
    sd_bus_slot_unref(slot);
    return true;
}

Mpris::Mpris(Server &s) : m_server(s) {
    if (const char *e = getenv("FBWL_MPRIS"); e && strcmp(e, "0") == 0)
        return;
    m_conn = std::make_unique<UserBus>(s.loop, "media keys");
    m_bus = m_conn->bus();
    if (!m_bus) {
        m_conn.reset();
        return;
    }
    sd_bus_match_signal_async(m_bus, &m_changed, nullptr, kPath, "org.freedesktop.DBus.Properties",
                              "PropertiesChanged", MprisCallbacks::changed, nullptr, this);
    m_conn->flush();
}

Mpris::~Mpris() {
    m_changed = sd_bus_slot_unref(m_changed);
    m_conn.reset(); // closed: the answers still out end with it
    m_bus = nullptr;
}

void Mpris::send(Command c) {
    if (!m_bus)
        return;
    auto q = std::make_shared<Query>();
    q->mpris = this;
    q->cmd = c;
    sd_bus_message *msg = nullptr;
    if (sd_bus_message_new_method_call(m_bus, &msg, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                                       "org.freedesktop.DBus", "ListNames") < 0)
        return;
    callWithCtx(m_bus, msg, MprisCallbacks::names, new QueryCtx{q, 0}, kAnswerUsec);
    m_conn->flush();
}

void Mpris::ask(const std::shared_ptr<Query> &q, size_t i) {
    sd_bus_message *msg = nullptr;
    if (sd_bus_message_new_method_call(m_bus, &msg, q->players[i].name.c_str(), kPath,
                                       "org.freedesktop.DBus.Properties", "Get") < 0 ||
        sd_bus_message_append(msg, "ss", kPlayer, "PlaybackStatus") < 0) {
        sd_bus_message_unref(msg);
        if (--q->waiting == 0)
            answered(q);
        return;
    }
    if (!callWithCtx(m_bus, msg, MprisCallbacks::status, new QueryCtx{q, i}, kAnswerUsec) && --q->waiting == 0)
        answered(q);
    m_conn->flush();
}

void Mpris::answered(const std::shared_ptr<Query> &q) {
    int i = chooseMediaPlayer(q->players, m_lastPlaying);
    if (i < 0) {
        if (!m_saidNone)
            wlr_log(WLR_INFO, "media keys: no media player (MPRIS) on the session bus");
        m_saidNone = true;
        return;
    }
    m_saidNone = false;
    const MediaPlayer &p = q->players[static_cast<size_t>(i)];
    if (p.status == "Playing")
        m_lastPlaying = p.owner;
    sd_bus_call_method_async(m_bus, nullptr, p.owner.c_str(), kPath, kPlayer, methodName(q->cmd), nullptr, nullptr,
                             "");
    m_conn->flush();
}

} // namespace fbwl
