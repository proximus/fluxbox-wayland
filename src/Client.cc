// Client.cc - common client behaviour.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Client.hh"
#include "IconTheme.hh"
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

void Client::setIcon(std::string name, std::vector<SurfacePtr> images) {
    m_iconName = std::move(name);
    m_iconImages = std::move(images);
    m_iconCache.clear();
    if (window) {
        window->redraw();
        server.notifyWindowChanged(window);
    }
}

cairo_surface_t *Client::icon(int px) {
    if (px <= 0 || px > 1024)
        return nullptr;
    // a new app id (or reconfigure: theme, desktop entries) may give another
    std::string key = std::to_string(server.iconGeneration) + "\n" + appId() + "\n" + instanceName();
    if (key != m_iconKey) {
        m_iconCache.clear();
        m_iconKey = key;
    }
    if (auto it = m_iconCache.find(px); it != m_iconCache.end())
        return it->second.get();
    if (m_iconCache.size() >= 8) // sizes of old scales
        m_iconCache.clear();
    SurfacePtr s;
    const std::string &theme = server.iconTheme();
    // xdg-toplevel-icon: a name found in the theme comes before the images
    if (!m_iconName.empty())
        if (std::string p = findIcon(m_iconName, px, 1, theme); !p.empty())
            s.reset(loadImage(p, px, px));
    if (!s && !m_iconImages.empty())
        s = iconAtSize(m_iconImages, px);
    if (!s && m_iconImages.empty())
        if (std::string p = findAppIcon(appId(), instanceName(), px, 1, theme); !p.empty())
            s.reset(loadImage(p, px, px));
    return (m_iconCache[px] = std::move(s)).get();
}

std::string Client::iconSource() {
    const std::string &theme = server.iconTheme();
    if (!m_iconName.empty() && !findIcon(m_iconName, 32, 1, theme).empty())
        return "name:" + m_iconName;
    if (!m_iconImages.empty()) {
        std::string o = "pixmap:";
        for (size_t i = 0; i < m_iconImages.size(); ++i)
            o += (i ? "," : "") + std::to_string(cairo_image_surface_get_width(m_iconImages[i].get())) + "x" +
                 std::to_string(cairo_image_surface_get_height(m_iconImages[i].get()));
        return o;
    }
    if (std::string p = findAppIcon(appId(), instanceName(), 32, 1, theme); !p.empty())
        return "theme:" + p;
    return "none";
}

void Client::handleMap() {
    mapped = true;
    if (window)
        return;
    server.remember->checkReload(); // the apps file edited by hand since
    // Remember rules may want this client to join an existing window as tab
    if (Window *target = server.remember->groupTarget(this)) {
        target->attachClient(this, false);
        target->updateVisibility();
        if (target->isVisible() && server.config.scrBool("focusNewWindows", true) &&
            server.focusRequestAllowed(target))
            server.focusWindow(target, true);
        return;
    }
    ruleParent = server.remember->parentFor(this);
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
    ruleParent = nullptr; // the rule is asked again when it is mapped again
    // [Close] {yes} in the apps file: its remembered values saved now
    if (window && server.remember)
        server.remember->clientClosing(this, window);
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
    server.requestFocus(window, this);
}

void Client::handleDestroy() {
    if (window)
        window->removeClient(this);
    delete this;
}

} // namespace fbwl
