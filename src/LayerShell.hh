// LayerShell.hh - wlr-layer-shell surfaces (panels, wallpapers, launchers).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "Listener.hh"
#include "Server.hh"
#include "wlr.hh"

namespace fbwl {

class Output;

class LayerSurface {
public:
    LayerSurface(Server &s, wlr_layer_surface_v1 *ls);
    ~LayerSurface();

    Server &server;
    wlr_layer_surface_v1 *layer;
    wlr_scene_layer_surface_v1 *scene = nullptr;
    wlr_scene_tree *popupTree = nullptr;
    Output *output = nullptr;
    NodeTag tag;
    bool mapped = false;

    bool wantsKeyboard() const {
        return layer->current.keyboard_interactive != ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE;
    }
    bool exclusiveKeyboard() const {
        return layer->current.keyboard_interactive == ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE &&
               layer->current.layer >= ZWLR_LAYER_SHELL_V1_LAYER_TOP;
    }

private:
    Listener m_map, m_unmap, m_commit, m_destroy, m_newPopup;
};

// Arrange all layer surfaces of an output and compute its usable area.
void arrangeLayers(Server &s, Output *o);

} // namespace fbwl
