// LayerShell.cc - wlr-layer-shell surfaces.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "LayerShell.hh"

#include <algorithm>
#include "Client.hh"
#include "Output.hh"

namespace fbwl {

LayerSurface::LayerSurface(Server &s, wlr_layer_surface_v1 *ls) : server(s), layer(ls) {
    tag = {NodeTag::LayerSurface, this};
    ls->data = this;
    if (!ls->output) {
        Output *o = s.cursorOutput();
        if (!o)
            o = s.primaryOutput();
        if (!o) {
            wlr_layer_surface_v1_destroy(ls);
            return;
        }
        ls->output = o->wlr;
    }
    output = static_cast<Output *>(ls->output->data);
    int idx = std::clamp(static_cast<int>(ls->pending.layer), 0, 3);
    scene = wlr_scene_layer_surface_v1_create(s.layerTree[idx], ls);
    scene->tree->node.data = &tag;
    popupTree = wlr_scene_tree_create(s.layerTree[idx]);

    m_map.connect(&ls->surface->events.map, [this](void *) {
        mapped = true;
        arrangeLayers(server, output);
        if (wantsKeyboard() && layer->current.layer >= ZWLR_LAYER_SHELL_V1_LAYER_TOP)
            server.focusLayer(this);
    });
    m_unmap.connect(&ls->surface->events.unmap, [this](void *) {
        mapped = false;
        if (server.focusedLayer == this) {
            server.focusedLayer = nullptr;
            server.revertFocus();
        }
        arrangeLayers(server, output);
    });
    m_commit.connect(&ls->surface->events.commit, [this](void *) {
        if (!output)
            return;
        // move to the right layer tree if the client changed layers
        int want = std::clamp(static_cast<int>(layer->current.layer), 0, 3);
        if (scene->tree->node.parent != server.layerTree[want]) {
            wlr_scene_node_reparent(&scene->tree->node, server.layerTree[want]);
            wlr_scene_node_reparent(&popupTree->node, server.layerTree[want]);
        }
        if (layer->initial_commit || layer->current.committed)
            arrangeLayers(server, output);
    });
    m_newPopup.connect(&ls->events.new_popup, [this](void *data) {
        auto *popup = static_cast<wlr_xdg_popup *>(data);
        createXdgPopup(server, popup, popupTree);
    });
    m_destroy.connect(&ls->events.destroy, [this](void *) { delete this; });
    s.layerSurfaces.push_back(this);
}

LayerSurface::~LayerSurface() {
    m_map.disconnect();
    m_unmap.disconnect();
    m_commit.disconnect();
    m_newPopup.disconnect();
    m_destroy.disconnect();
    server.layerSurfaces.remove(this);
    if (server.focusedLayer == this) {
        server.focusedLayer = nullptr;
        server.revertFocus();
    }
    if (popupTree)
        wlr_scene_node_destroy(&popupTree->node);
    if (output)
        arrangeLayers(server, output);
}

void arrangeLayers(Server &s, Output *o) {
    if (!o)
        return;
    o->updateBox();
    wlr_box full = o->box;
    wlr_box usable = full;
    // exclusive zones first, top layers first like other compositors
    for (int pass = 0; pass < 2; ++pass) {
        for (int l = 3; l >= 0; --l) {
            for (LayerSurface *ls : s.layerSurfaces) {
                if (ls->output != o || !ls->scene)
                    continue;
                if (static_cast<int>(ls->layer->current.layer) != l)
                    continue;
                bool exclusive = ls->layer->current.exclusive_zone > 0;
                if ((pass == 0) != exclusive)
                    continue;
                if (!ls->layer->initialized)
                    continue;
                wlr_scene_layer_surface_v1_configure(ls->scene, &full, &usable);
                int lx, ly;
                wlr_scene_node_coords(&ls->scene->tree->node, &lx, &ly);
                wlr_scene_node_set_position(&ls->popupTree->node, lx, ly);
            }
        }
    }
    o->usable = usable;
}

} // namespace fbwl
