// Clipboard.cc - a copy of the selection that outlives its program.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Clipboard.hh"

#include "Listener.hh"
#include "Server.hh"
#include "wlr.hh"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <list>
#include <memory>
#include <unistd.h>
#include <vector>

namespace fbwl {

namespace {

constexpr int kReadTimeoutMs = 5000; // a program that never finishes sending

std::vector<std::string> typesOf(const wl_array &a) {
    std::vector<std::string> out;
    auto **p = static_cast<char **>(a.data);
    for (size_t i = 0; i < a.size / sizeof(char *); ++i)
        out.emplace_back(p[i]);
    return out;
}

void addType(wl_array &a, const std::string &t) {
    auto **p = static_cast<char **>(wl_array_add(&a, sizeof(char *)));
    if (p)
        *p = strdup(t.c_str());
}

} // namespace

struct Clipboard::Slot {
    // one type being read from the program that copied
    struct Transfer {
        Slot *slot;
        size_t index; // in the types read, for the order
        std::string type, data;
        bool tooBig = false; // read on to the end (closing early would kill the program with SIGPIPE)
        int fd = -1;
        wl_event_source *source = nullptr;
    };
    // the kept copy going to a program that pastes
    struct Writer {
        Slot *slot;
        std::shared_ptr<const std::string> data;
        size_t off = 0;
        int fd = -1;
        wl_event_source *source = nullptr;
    };
    struct Kept {
        size_t index;
        std::string type;
        std::shared_ptr<const std::string> data;
    };
    // the compositor's own source with the kept copy
    struct OwnData {
        wlr_data_source base;
        Slot *slot;
    };
    struct OwnPrimary {
        wlr_primary_selection_source base;
        Slot *slot;
    };

    Clipboard &cb;
    bool primary;
    Listener changed;
    void *own = nullptr; // OwnData / OwnPrimary while it is the selection
    std::list<std::unique_ptr<Transfer>> reading;
    std::vector<Kept> next, kept; // being read / complete
    std::list<std::unique_ptr<Writer>> writers;
    bool restoreWhenRead = false;
    bool tooBig = false; // a type above session.clipboard.maxSize: nothing kept
    wl_event_source *timer = nullptr, *idle = nullptr;

    Slot(Clipboard &c, bool prim) : cb(c), primary(prim) {
        wlr_seat *seat = cb.m_server.seat;
        changed.connect(primary ? &seat->events.set_primary_selection : &seat->events.set_selection,
                        [this](void *) { selectionChanged(); });
    }

    ~Slot() {
        changed.disconnect();
        cancelReading();
        if (idle)
            wl_event_source_remove(idle);
        for (auto &w : writers) {
            wl_event_source_remove(w->source);
            close(w->fd);
        }
        if (own) { // the seat would destroy it later, with this gone
            uint32_t serial = wl_display_next_serial(cb.m_server.display);
            if (primary)
                wlr_seat_set_primary_selection(cb.m_server.seat, nullptr, serial);
            else
                wlr_seat_set_selection(cb.m_server.seat, nullptr, serial);
        }
    }

    void *current() const {
        wlr_seat *seat = cb.m_server.seat;
        return primary ? static_cast<void *>(seat->primary_selection_source)
                       : static_cast<void *>(seat->selection_source);
    }
    bool enabled() const { return cb.m_cfg.keep && (!primary || cb.m_cfg.primary); }

    void selectionChanged() {
        void *cur = current();
        if (cur && cur == own)
            return;
        if (cur) {
            copyFrom(cur);
            return;
        }
        // empty: the program that copied is gone (or cleared it)
        if (!enabled())
            return;
        if (!reading.empty())
            restoreWhenRead = true;
        else
            restoreLater();
    }

    void cancelReading() {
        for (auto &t : reading) {
            wl_event_source_remove(t->source);
            close(t->fd);
        }
        reading.clear();
        next.clear();
        tooBig = false;
        if (timer) {
            wl_event_source_remove(timer);
            timer = nullptr;
        }
        restoreWhenRead = false;
    }

    void copyFrom(void *src) {
        cancelReading();
        kept.clear();
        if (!enabled())
            return;
        auto offered = primary ? typesOf(static_cast<wlr_primary_selection_source *>(src)->mime_types)
                               : typesOf(static_cast<wlr_data_source *>(src)->mime_types);
        auto types = clipboardTypesToKeep(offered, primary);
        if (types.empty() && clipboardIsSecret(offered))
            wlr_log(WLR_DEBUG, "clipboard: a password, not kept");
        for (size_t i = 0; i < types.size(); ++i) {
            int fds[2];
            // only our end is non-blocking: programs write as to a blocking pipe
            if (pipe2(fds, O_CLOEXEC) < 0)
                break;
            fcntl(fds[0], F_SETFL, fcntl(fds[0], F_GETFL) | O_NONBLOCK);
            // the source owns (and closes) the write end
            if (primary)
                wlr_primary_selection_source_send(static_cast<wlr_primary_selection_source *>(src),
                                                  types[i].c_str(), fds[1]);
            else
                wlr_data_source_send(static_cast<wlr_data_source *>(src), types[i].c_str(), fds[1]);
            auto t = std::make_unique<Transfer>();
            t->slot = this;
            t->index = i;
            t->type = types[i];
            t->fd = fds[0];
            t->source = wl_event_loop_add_fd(cb.m_server.loop, fds[0], WL_EVENT_READABLE, readable, t.get());
            reading.push_back(std::move(t));
        }
        if (!reading.empty())
            timer = wl_event_loop_add_timer(
                cb.m_server.loop, [](void *d) { static_cast<Slot *>(d)->readTimeout(); return 0; }, this);
        if (timer)
            wl_event_source_timer_update(timer, kReadTimeoutMs);
    }

    static int readable(int fd, uint32_t mask, void *d) {
        auto *t = static_cast<Transfer *>(d);
        Slot *s = t->slot;
        char buf[65536];
        for (;;) {
            ssize_t n = read(fd, buf, sizeof buf);
            if (n > 0) {
                if (t->tooBig)
                    continue;
                t->data.append(buf, size_t(n));
                if (t->data.size() > s->cb.m_cfg.maxBytes) {
                    wlr_log(WLR_INFO, "clipboard: %s larger than session.clipboard.maxSize, nothing kept",
                            t->type.c_str());
                    t->tooBig = s->tooBig = true;
                    t->data.clear();
                    t->data.shrink_to_fit();
                }
                continue;
            }
            if (n < 0 && (errno == EAGAIN || errno == EINTR) && !(mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)))
                return 0;
            // nothing at all is no copy (the program may have gone while it sent)
            s->finish(t, n == 0 && !t->tooBig && !t->data.empty());
            return 0;
        }
    }

    void finish(Transfer *t, bool ok) {
        if (ok)
            next.push_back({t->index, t->type, std::make_shared<const std::string>(std::move(t->data))});
        wl_event_source_remove(t->source);
        close(t->fd);
        reading.remove_if([t](const auto &p) { return p.get() == t; });
        if (reading.empty())
            readDone();
    }

    // what has not come in time is not kept; readDone (through finish) removes the timer
    void readTimeout() {
        while (!reading.empty())
            finish(reading.front().get(), false);
    }

    void readDone() {
        if (timer) {
            wl_event_source_remove(timer);
            timer = nullptr;
        }
        std::sort(next.begin(), next.end(), [](const Kept &a, const Kept &b) { return a.index < b.index; });
        kept = std::move(next);
        next.clear();
        if (tooBig)
            kept.clear();
        tooBig = false;
        if (restoreWhenRead) {
            restoreWhenRead = false;
            restoreLater();
        }
    }

    // not from within the seat's signal (the old source is being destroyed)
    void restoreLater() {
        if (idle || kept.empty())
            return;
        idle = wl_event_loop_add_idle(
            cb.m_server.loop, [](void *d) { static_cast<Slot *>(d)->restore(); }, this);
    }

    void restore() {
        idle = nullptr;
        if (current() || kept.empty() || !enabled())
            return;
        size_t bytes = 0;
        for (const auto &k : kept)
            bytes += k.data->size();
        wlr_log(WLR_INFO, "clipboard: the %s's owner is gone, offering the copy kept (%zu types, %zu bytes)",
                primary ? "primary selection" : "clipboard", kept.size(), bytes);
        uint32_t serial = wl_display_next_serial(cb.m_server.display);
        if (primary) {
            static const wlr_primary_selection_source_impl impl = [] {
                wlr_primary_selection_source_impl i{};
                i.send = [](wlr_primary_selection_source *src, const char *type, int fd) {
                    auto *o = wl_container_of(src, static_cast<OwnPrimary *>(nullptr), base);
                    o->slot->serve(type, fd);
                };
                i.destroy = [](wlr_primary_selection_source *src) {
                    auto *o = wl_container_of(src, static_cast<OwnPrimary *>(nullptr), base);
                    if (o->slot)
                        o->slot->own = nullptr;
                    delete o;
                };
                return i;
            }();
            auto *o = new OwnPrimary{};
            o->slot = this;
            wlr_primary_selection_source_init(&o->base, &impl);
            for (const auto &k : kept)
                addType(o->base.mime_types, k.type);
            own = o;
            wlr_seat_set_primary_selection(cb.m_server.seat, &o->base, serial);
        } else {
            static const wlr_data_source_impl impl = [] {
                wlr_data_source_impl i{};
                i.send = [](wlr_data_source *src, const char *type, int32_t fd) {
                    auto *o = wl_container_of(src, static_cast<OwnData *>(nullptr), base);
                    o->slot->serve(type, fd);
                };
                i.destroy = [](wlr_data_source *src) {
                    auto *o = wl_container_of(src, static_cast<OwnData *>(nullptr), base);
                    if (o->slot)
                        o->slot->own = nullptr;
                    delete o;
                };
                return i;
            }();
            auto *o = new OwnData{};
            o->slot = this;
            wlr_data_source_init(&o->base, &impl);
            for (const auto &k : kept)
                addType(o->base.mime_types, k.type);
            own = o;
            wlr_seat_set_selection(cb.m_server.seat, &o->base, serial);
        }
    }

    void serve(const char *type, int fd) {
        auto it = std::find_if(kept.begin(), kept.end(), [type](const Kept &k) { return k.type == type; });
        if (it == kept.end()) {
            close(fd);
            return;
        }
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
        auto w = std::make_unique<Writer>();
        w->slot = this;
        w->data = it->data;
        w->fd = fd;
        w->source = wl_event_loop_add_fd(cb.m_server.loop, fd, WL_EVENT_WRITABLE, writable, w.get());
        writers.push_back(std::move(w));
    }

    static int writable(int fd, uint32_t mask, void *d) {
        auto *w = static_cast<Writer *>(d);
        while (w->off < w->data->size()) {
            ssize_t n = write(fd, w->data->data() + w->off, w->data->size() - w->off);
            if (n > 0) {
                w->off += size_t(n);
                continue;
            }
            if (n < 0 && (errno == EAGAIN || errno == EINTR) && !(mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)))
                return 0;
            break; // the reader went away
        }
        Slot *s = w->slot;
        wl_event_source_remove(w->source);
        close(w->fd);
        s->writers.remove_if([w](const auto &p) { return p.get() == w; });
        return 0;
    }

    std::string describe() const {
        std::string state = own && current() == own ? "kept" : current() ? "program" : "none";
        if (!reading.empty())
            state += "+reading";
        std::string types;
        size_t bytes = 0;
        for (const auto &k : kept) {
            types += (types.empty() ? "" : ",") + k.type;
            bytes += k.data->size();
        }
        return state + "\t" + (types.empty() ? "-" : types) + "\t" + std::to_string(bytes);
    }
};

Clipboard::Clipboard(Server &s) : m_server(s) {
    reconfigure();
    m_clipboard = std::make_unique<Slot>(*this, false);
    m_primary = std::make_unique<Slot>(*this, true);
}

Clipboard::~Clipboard() = default;

void Clipboard::reconfigure() {
    m_cfg.keep = m_server.config.boolean("session.clipboard.keep", true);
    m_cfg.primary = m_server.config.boolean("session.clipboard.primary", false);
    int mib = m_server.config.integer("session.clipboard.maxSize", 32);
    m_cfg.maxBytes = size_t(mib < 1 ? 1 : mib) << 20;
}

std::string Clipboard::describe() const {
    auto split = [](const std::string &d, const char *prefix) {
        size_t a = d.find('\t'), b = d.find('\t', a + 1);
        return std::string(prefix) + "=" + d.substr(0, a) + "\t" + prefix + "Types=" + d.substr(a + 1, b - a - 1) +
               "\t" + prefix + "Bytes=" + d.substr(b + 1);
    };
    return split(m_clipboard->describe(), "clipboard") + "\t" + split(m_primary->describe(), "primary");
}

} // namespace fbwl
