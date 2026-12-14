// Listener.hh - RAII wrapper around wl_listener with std::function callbacks.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "wlr.hh"

#include <functional>

namespace fbwl {

class Listener {
public:
    using Fn = std::function<void(void *)>;

    Listener() {
        m_hook.self = this;
        m_hook.l.notify = &Listener::thunk;
        wl_list_init(&m_hook.l.link);
    }
    ~Listener() { disconnect(); }
    Listener(const Listener &) = delete;
    Listener &operator=(const Listener &) = delete;

    void connect(wl_signal *sig, Fn fn) {
        disconnect();
        m_fn = std::move(fn);
        wl_signal_add(sig, &m_hook.l);
    }
    void disconnect() {
        wl_list_remove(&m_hook.l.link);
        wl_list_init(&m_hook.l.link);
    }
    bool connected() const { return !wl_list_empty(&m_hook.l.link); }

private:
    struct Hook {
        wl_listener l;
        Listener *self;
    };
    static void thunk(wl_listener *l, void *data) {
        Hook *h = wl_container_of(l, h, l);
        // copy so the callback may safely disconnect/destroy the listener
        Fn fn = h->self->m_fn;
        fn(data);
    }
    Hook m_hook;
    Fn m_fn;
};

// Convenience for connecting many listeners owned by one object.
#define FBWL_CONNECT(listener, signal, ...) (listener).connect(&(signal), [=, this](void *data) { (void)data; __VA_ARGS__; })

} // namespace fbwl
