// Output.hh - a monitor ("head" in fluxbox terms).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "AdaptiveSync.hh"
#include "Hdr.hh"
#include "RefreshStats.hh"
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

    // Adaptive sync (VRR) as the monitor's setting and what it shows want
    // it (Server::adaptiveSyncPlan): switched in a frame commit when that
    // differs from what it has (when the driver refuses, not tried again
    // until the setting changes); held steady at the highest rate by
    // asking for the next frame after each one.
    bool adaptiveSyncRefused = false;
    // its adaptive sync setting, worked out again only when the settings
    // changed (Config::generation): asked for at every frame
    AdaptiveSyncMode adaptiveSyncModeCached() const;
    void adaptiveSyncSettingChanged(); // try again, at the next frame
    uint64_t frames = 0;               // frames committed (_outputs)
    uint64_t repeats = 0;              // of them the shown one again (held steady)
    uint64_t deferred = 0;             // new frames that waited for the GPU (held steady)
    RefreshStats refresh;              // the time between refreshes, the late ones (_outputs)
    // Tearing page flips for the client Server::tearingClient names. When
    // the driver refuses one the frame waits for the refresh instead, and
    // none is asked for again until no client wants it any more (wlroots
    // logs each refused one).
    bool tearingRefused = false;
    bool lastTearing = false; // the last frame was a tearing page flip (_outputs)

    // HDR (Hdr.hh): what the monitor and the renderer can, whether it is on
    // now. applyHdr takes the setting (why it cannot be on is said once in
    // the log); it is switched in the monitor's next frame (commitFrame):
    // the render format and the image description in the state the scene
    // draws, so the frame is drawn for it. When the driver refuses, not
    // tried again until the setting changes.
    bool hdrMonitorCan() const;
    bool hdrRendererCan() const;
    bool hdrOn() const;
    HdrPlan hdrPlanFor(bool wanted) const { return hdrPlan(wanted, hdrMonitorCan(), hdrRendererCan()); }
    void applyHdr(bool wanted);
    bool hdrRefused = false;

private:
    void commitFrame();
    // Held steady with nothing new to show, the frame on the screen is
    // committed once more: a page flip, no rendering, so a busy GPU (a
    // game in the background) cannot make it late (with adaptive sync a
    // late frame lowers the refresh: the OLED flickers). The page flip's
    // frame event comes again: the next refresh.
    void repeatShownFrame();
    void holdShownBuffer(wlr_buffer *b); // our frame on the screen (locked), nullptr: none (or a client's)
    // A new frame drawn and kept until the GPU is done with it (its render
    // fence; nextFrameStep), then committed at the next refresh.
    struct Waiting;
    std::unique_ptr<Waiting> m_waiting;
    void commitWaiting();
    void dropWaiting();
    bool commitState(wlr_output_state &st, bool vrr, bool enabled, bool wantsTearing); // a new frame's state
    wlr_buffer *m_shownBuffer = nullptr;
    int64_t m_frameEventNs = 0; // when the frame event of the frame being committed came
    HdrBlocker m_hdrBlockerSaid = HdrBlocker::None; // said in the log already
    bool m_hdrWanted = false; // the plan: on
    uint32_t m_sdrFormat = DRM_FORMAT_XRGB8888; // the format before HDR went on, for off
    uint32_t hdrFormat() const;
    mutable uint64_t m_syncModeGeneration = 0;
    mutable AdaptiveSyncMode m_syncMode = AdaptiveSyncMode::Fullscreen;
    Listener m_frame, m_requestState, m_destroy, m_commit, m_precommit, m_present;
};

} // namespace fbwl
