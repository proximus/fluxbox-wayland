// Client.cc - common client behaviour.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Client.hh"
#include "Placement.hh"
#include "Remember.hh"
#include "Server.hh"
#include "Window.hh"

#include <csignal>

namespace fbwl {

Client::Client(Server &s) : server(s) {
    static uint64_t counter = 0;
    creationOrder = ++counter;
}

Client::~Client() {
    server.clientGone(this);
    if (tree)
        wlr_scene_node_destroy(&tree->node);
}

void Client::kill() {
    pid_t p = pid();
    if (p > 0 && p != getpid())
        ::kill(p, SIGKILL);
    else
        sendClose();
}

void Client::setVisible(bool on) { m_visible = on; }

std::string Client::displayTitle() const {
    std::string t = title();
    if (t.empty())
        t = appId();
    return t;
}

void Client::handleMap() {
    mapped = true;
    if (window)
        return;
    // Remember rules may want this client to join an existing window as tab
    if (Window *target = server.remember->groupTarget(this)) {
        target->attachClient(this, false);
        target->updateVisibility();
        return;
    }
    Window *w = new Window(server, this);
    // transient windows go to the parent's workspace and layer
    if (Window *p = w->transientParent()) {
        w->workspace = p->workspace;
        w->layer = p->layer;
        w->sticky = p->sticky;
    } else {
        w->workspace = server.currentWorkspace;
    }
    placeWindow(server, w);
    server.remember->apply(this, w);
    server.addWindow(w);
    initialMapDone = true;
}

void Client::handleUnmap() {
    mapped = false;
    if (window)
        window->removeClient(this); // may delete the window
}

void Client::handleCommit() {
    if (window)
        window->clientCommitted(this);
}

void Client::handleTitleChange() {
    if (window) {
        window->redraw();
        server.notifyWindowChanged(window);
    }
}

void Client::handleRequestMove() {
    if (window && window->active() == this)
        server.beginMove(window);
}

void Client::handleRequestResize(uint32_t edges) {
    if (window && window->active() == this)
        server.beginResize(window, edges);
}

void Client::handleRequestMaximize(bool horz, bool vert, bool) {
    if (!window)
        return;
    window->setMaximized(horz, vert);
}

void Client::handleRequestFullscreen(bool on) {
    if (window)
        window->setFullscreen(on);
}

void Client::handleRequestMinimize(bool on) {
    if (!window)
        return;
    if (on)
        window->iconify();
    else
        window->deiconify(true);
}

void Client::handleRequestActivate() {
    if (!window)
        return;
    // already the focused client: nothing to do (re-activating would start
    // a focus loop with clients that request activation on every focus-in)
    if (server.focused == window && window->active() == this && !window->minimized &&
        window->onWorkspace(server.currentWorkspace))
        return;
    window->activateClient(this);
    if (window->minimized)
        window->deiconify(true);
    else {
        if (!window->onWorkspace(server.currentWorkspace))
            server.setWorkspace(window->workspace);
        server.focusWindow(window, true);
    }
}

void Client::handleDestroy() {
    if (window)
        window->removeClient(this);
    delete this;
}

} // namespace fbwl
