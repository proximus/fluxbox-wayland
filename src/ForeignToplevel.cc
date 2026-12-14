// ForeignToplevel.cc - taskbar protocols.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "ForeignToplevel.hh"
#include "Client.hh"
#include "Output.hh"
#include "Server.hh"
#include "Window.hh"

#include <algorithm>

namespace fbwl {

struct ForeignToplevelManager::Handle {
    Window *win = nullptr;
    wlr_foreign_toplevel_handle_v1 *wlr = nullptr;
    wlr_ext_foreign_toplevel_handle_v1 *ext = nullptr;
    wlr_output *output = nullptr;
    std::string title, appId;
    Listener activate, close, maximize, minimize, fullscreen;
};

ForeignToplevelManager::ForeignToplevelManager(Server &s) : m_server(s) {
    m_wlr = wlr_foreign_toplevel_manager_v1_create(s.display);
    m_ext = wlr_ext_foreign_toplevel_list_v1_create(s.display, 1);
}

ForeignToplevelManager::~ForeignToplevelManager() { m_handles.clear(); }

void ForeignToplevelManager::add(Window *w) {
    if (m_handles.count(w))
        return;
    auto h = std::make_unique<Handle>();
    h->win = w;
    h->wlr = wlr_foreign_toplevel_handle_v1_create(m_wlr);
    Handle *hp = h.get();
    Server &s = m_server;
    auto alive = [&s](Window *win) { return std::find(s.windows.begin(), s.windows.end(), win) != s.windows.end(); };
    h->activate.connect(&h->wlr->events.request_activate, [hp, &s, alive](void *) {
        if (!alive(hp->win))
            return;
        if (hp->win->minimized)
            hp->win->deiconify(true);
        else {
            if (!hp->win->onWorkspace(s.currentWorkspace))
                s.setWorkspace(hp->win->workspace);
            s.focusWindow(hp->win, true);
        }
    });
    h->close.connect(&h->wlr->events.request_close, [hp, alive](void *) {
        if (alive(hp->win))
            hp->win->close();
    });
    h->maximize.connect(&h->wlr->events.request_maximize, [hp, alive](void *d) {
        auto *ev = static_cast<wlr_foreign_toplevel_handle_v1_maximized_event *>(d);
        if (alive(hp->win))
            hp->win->setMaximized(ev->maximized, ev->maximized);
    });
    h->minimize.connect(&h->wlr->events.request_minimize, [hp, alive](void *d) {
        auto *ev = static_cast<wlr_foreign_toplevel_handle_v1_minimized_event *>(d);
        if (!alive(hp->win))
            return;
        if (ev->minimized)
            hp->win->iconify();
        else
            hp->win->deiconify(true);
    });
    h->fullscreen.connect(&h->wlr->events.request_fullscreen, [hp, alive](void *d) {
        auto *ev = static_cast<wlr_foreign_toplevel_handle_v1_fullscreen_event *>(d);
        if (alive(hp->win))
            hp->win->setFullscreen(ev->fullscreen);
    });
    m_handles[w] = std::move(h);
    update(w);
}

void ForeignToplevelManager::remove(Window *w) {
    auto it = m_handles.find(w);
    if (it == m_handles.end())
        return;
    Handle *h = it->second.get();
    h->activate.disconnect();
    h->close.disconnect();
    h->maximize.disconnect();
    h->minimize.disconnect();
    h->fullscreen.disconnect();
    if (h->wlr)
        wlr_foreign_toplevel_handle_v1_destroy(h->wlr);
    if (h->ext)
        wlr_ext_foreign_toplevel_handle_v1_destroy(h->ext);
    m_handles.erase(it);
}

void ForeignToplevelManager::update(Window *w) {
    auto it = m_handles.find(w);
    if (it == m_handles.end())
        return;
    Handle *h = it->second.get();
    Client *c = w->active();
    std::string title = w->title();
    std::string app = c ? c->appId() : "";
    if (title != h->title)
        wlr_foreign_toplevel_handle_v1_set_title(h->wlr, title.c_str());
    if (app != h->appId)
        wlr_foreign_toplevel_handle_v1_set_app_id(h->wlr, app.c_str());
    wlr_foreign_toplevel_handle_v1_set_activated(h->wlr, w == m_server.focused);
    wlr_foreign_toplevel_handle_v1_set_minimized(h->wlr, w->minimized);
    wlr_foreign_toplevel_handle_v1_set_maximized(h->wlr, w->isMaximized());
    wlr_foreign_toplevel_handle_v1_set_fullscreen(h->wlr, w->fullscreen);
    Output *o = m_server.outputForWindow(w);
    wlr_output *wo = o ? o->wlr : nullptr;
    if (wo != h->output) {
        if (h->output)
            wlr_foreign_toplevel_handle_v1_output_leave(h->wlr, h->output);
        if (wo)
            wlr_foreign_toplevel_handle_v1_output_enter(h->wlr, wo);
        h->output = wo;
    }
    wlr_ext_foreign_toplevel_handle_v1_state st{};
    st.title = title.c_str();
    st.app_id = app.c_str();
    if (!h->ext)
        h->ext = wlr_ext_foreign_toplevel_handle_v1_create(m_ext, &st);
    else if (title != h->title || app != h->appId)
        wlr_ext_foreign_toplevel_handle_v1_update_state(h->ext, &st);
    h->title = title;
    h->appId = app;
}

} // namespace fbwl
