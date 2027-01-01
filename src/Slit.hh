// Slit.hh - fluxbox' slit: X11 dock apps (windows that start withdrawn,
// e.g. gkrellm -w) stacked at an edge of a monitor instead of being
// managed as windows. (WindowMaker style dock apps that draw in an icon
// window are not handled yet.) Wayland has no dock apps (panels use
// layer-shell).
//
// Settings as in fluxbox' init: session.screen0.slit.placement, .layer,
// .autoHide, .maxOver, .alpha, .onhead, and session.slitlistFile (the
// order of the dock apps). The style's slit, slit.borderWidth,
// slit.borderColor and slit.bevelWidth draw it.
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "SceneImage.hh"
#include "Server.hh"
#include "SlitLayout.hh"

#include <memory>
#include <string>
#include <vector>

namespace fbwl {

class Client;
class Output;

class Slit {
public:
    explicit Slit(Server &s);
    ~Slit();
    Slit(const Slit &) = delete;
    Slit &operator=(const Slit &) = delete;

    void reconfigure();          // settings or style changed
    void arrange();              // position on its output, reserved space, drawing
    void add(Client *c);         // a dock app was mapped
    void remove(Client *c);      // unmapped or gone
    bool has(const Client *c) const;
    void clientResized(Client *c);

    bool contains(double lx, double ly) const; // the slit's area (frame and dock apps)
    void motion(double lx, double ly);         // auto hide
    void toggleAbove();
    void toggleHidden();
    void cycle(Client *c, int dir);            // move a dock app up (-1) or down (+1)

    Output *output() const { return m_output; }
    // the space reserved at its output's edges (0 with maxOver, autoHide or no dock apps)
    int strutTop() const { return m_reserve ? m_geom.strutTop : 0; }
    int strutBottom() const { return m_reserve ? m_geom.strutBottom : 0; }
    int strutLeft() const { return m_reserve ? m_geom.strutLeft : 0; }
    int strutRight() const { return m_reserve ? m_geom.strutRight : 0; }

    std::vector<Client *> clients() const;
    // its round corners on the screen (Corner bits)
    unsigned roundCorners() const;
    std::string describe() const; // for the _slit query
    SlitPlacement placement() const { return m_placement; }

    NodeTag tag;
    wlr_scene_tree *tree = nullptr;

private:
    void render();
    void setHidden(bool hidden);
    void readList();   // session.slitlistFile
    void saveList();
    std::string nameOf(const Client *c) const;
    void sortByList();

    Server &m_server;
    std::unique_ptr<SceneImage> m_frame;
    wlr_scene_tree *m_itemsTree = nullptr;
    std::vector<Client *> m_clients;
    std::vector<std::string> m_list; // dock app names in the order of the slitlist file
    SlitPlacement m_placement = SlitPlacement::RightBottom;
    Layer m_layer = Layer::Dock;
    bool m_autoHide = false, m_maxOver = false, m_reserve = false;
    bool m_autoRaise = false, m_pointerInside = false, m_raised = false; // slit.autoRaise
    void setRaised(bool above);
    bool m_hidden = false;
    int m_alpha = 255;
    Output *m_output = nullptr;
    SlitGeometry m_geom;
    wl_event_source *m_hideTimer = nullptr;
};

} // namespace fbwl
