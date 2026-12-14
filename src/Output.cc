// Output.cc - a monitor ("head" in fluxbox terms).
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Output.hh"
#include "Background.hh"
#include "SceneImage.hh"
#include "Server.hh"
#include "Toolbar.hh"

#include <algorithm>

namespace fbwl {

Output::Output(Server &s, wlr_output *o) : server(s), wlr(o) {
    o->data = this;
    wlr_output_init_render(o, s.allocator, s.renderer);

    wlr_output_state st;
    wlr_output_state_init(&st);
    wlr_output_state_set_enabled(&st, true);
    if (wlr_output_mode *mode = wlr_output_preferred_mode(o))
        wlr_output_state_set_mode(&st, mode);
    if (const char *sc = getenv("FBWL_SCALE"))
        wlr_output_state_set_scale(&st, std::max(0.5, atof(sc)));
    if (!wlr_output_commit_state(o, &st)) {
        // preferred mode failed (e.g. bandwidth); try the others
        wlr_output_mode *m;
        wl_list_for_each(m, &o->modes, link) {
            wlr_output_state_set_mode(&st, m);
            if (wlr_output_commit_state(o, &st))
                break;
        }
    }
    wlr_output_state_finish(&st);

    m_frame.connect(&o->events.frame, [this](void *) {
        if (!sceneOutput)
            return;
        wlr_scene_output_commit(sceneOutput, nullptr);
        timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        wlr_scene_output_send_frame_done(sceneOutput, &now);
    });
    m_requestState.connect(&o->events.request_state, [this](void *data) {
        auto *ev = static_cast<wlr_output_event_request_state *>(data);
        wlr_output_commit_state(wlr, ev->state);
        server.outputLayoutChanged();
    });
    m_destroy.connect(&o->events.destroy, [this](void *) {
        server.outputs.remove(this);
        delete this;
    });

    background = std::make_unique<SceneImage>(s.bgTree);
    float black[4] = {0, 0, 0, 1};
    backgroundRect = wlr_scene_rect_create(s.bgTree, 0, 0, black);
    wlr_scene_node_lower_to_bottom(&backgroundRect->node);

    wlr_output_layout_output *lo = wlr_output_layout_add_auto(s.outputLayout, o);
    sceneOutput = wlr_scene_output_create(s.scene, o);
    wlr_scene_output_layout_add_output(s.sceneLayout, lo, sceneOutput);
    updateBox();
}

Output::~Output() {
    m_frame.disconnect();
    m_requestState.disconnect();
    m_destroy.disconnect();
    if (backgroundRect)
        wlr_scene_node_destroy(&backgroundRect->node);
    if (lockTree)
        wlr_scene_node_destroy(&lockTree->node);
    if (lockBlank)
        wlr_scene_node_destroy(&lockBlank->node);
    background.reset();
    wlr->data = nullptr;
    server.outputLayoutChanged();
}

void Output::updateBox() {
    wlr_output_layout_get_box(server.outputLayout, wlr, &box);
    if (usable.width == 0 || usable.height == 0)
        usable = box;
    wlr_scene_node_set_position(&backgroundRect->node, box.x, box.y);
    wlr_scene_rect_set_size(backgroundRect, box.width, box.height);
    background->setPosition(box.x, box.y);
    if (lockBlank) {
        wlr_scene_node_set_position(&lockBlank->node, box.x, box.y);
        wlr_scene_rect_set_size(lockBlank, box.width, box.height);
    }
}

} // namespace fbwl
