// Output.hh - a monitor ("head" in fluxbox terms).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "Listener.hh"
#include "OutputModes.hh"
#include "wlr.hh"

#include <memory>
#include <vector>

namespace fbwl {

class Server;
class SceneImage;

class Output {
public:
    Output(Server &s, wlr_output *o);
    ~Output();

    Server &server;
    wlr_output *wlr;
    wlr_scene_output *sceneOutput = nullptr;
    wlr_box box{};    // layout coordinates
    wlr_box usable{}; // box minus layer shell exclusive zones and struts
    std::unique_ptr<SceneImage> background;
    wlr_scene_rect *backgroundRect = nullptr;
    wlr_scene_tree *lockTree = nullptr; // session lock surface for this output
    wlr_scene_rect *lockBlank = nullptr;

    void updateBox();
    // the monitor's modes (list: the wlroots modes in the same order)
    std::vector<ModeInfo> modeInfos(std::vector<wlr_output_mode *> *list = nullptr) const;
    ModeInfo currentMode() const;
    bool applyMode(const ModeInfo &m); // tested, then committed
    std::string name() const { return wlr->name ? wlr->name : ""; }

private:
    Listener m_frame, m_requestState, m_destroy;
};

} // namespace fbwl
