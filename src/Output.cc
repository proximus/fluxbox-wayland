// Output.cc - a monitor ("head" in fluxbox terms).
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Output.hh"

#include "Trace.hh"
#include "OutputModes.hh"
#include "Background.hh"
#include "SceneImage.hh"
#include "Server.hh"
#include "Toolbar.hh"
#include "Window.hh"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>
#include <xf86drm.h>

namespace fbwl {

namespace {
int64_t monotonicNs() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return int64_t(t.tv_sec) * 1000000000 + t.tv_nsec;
}
} // namespace

Output::Output(Server &s, wlr_output *o) : server(s), wlr(o) {
    o->data = this;
    wlr_output_init_render(o, s.allocator, s.renderer);

    // its monitor's own name (model, serial): settings under it win
    s.m_outputIds[o->name] = Server::outputId(o);

    wlr_output_state st;
    wlr_output_state_init(&st);
    wlr_output_state_set_enabled(&st, true);

    // Initial mode: the monitor's preferred resolution at its highest
    // refresh rate (many monitors mark 60 Hz as preferred even when they do
    // 240 Hz). FBWL_OUTPUT_MODE=preferred keeps the preferred mode instead.
    // Modes the output cannot drive are skipped (tested before committing).
    std::vector<wlr_output_mode *> list;
    std::vector<ModeInfo> infos;
    wlr_output_mode *m;
    wl_list_for_each(m, &o->modes, link) {
        list.push_back(m);
        infos.push_back({m->width, m->height, m->refresh, m->preferred});
    }
    const char *policy_env = getenv("FBWL_OUTPUT_MODE");
    ModePolicy policy = parseModePolicy(policy_env ? policy_env : "highest");
    bool committed = false;
    if (list.empty()) {
        // nested and headless outputs have no modes: any size, also the
        // one from session.screen0.output.<name>.mode
        ModeSetting want;
        std::string setting = s.outputSetting(o->name, "mode");
        int cw = o->width, ch = o->height;
        if (!setting.empty() && parseModeSetting(setting, want)) {
            wlr_output_state_set_custom_mode(&st, want.width, want.height, want.refresh ? want.refresh : 60000);
            cw = want.width;
            ch = want.height;
        }
        wlr_output_state_set_scale(&st, static_cast<float>(s.scaleFor(o, cw, ch)));
        committed = wlr_output_commit_state(o, &st);
    } else {
        std::string preferred;
        for (const ModeInfo &mi : infos)
            if (mi.preferred)
                preferred = describeMode(mi);
        // session.screen0.output.<name>.mode from init-wayland comes first
        std::vector<size_t> cands = modeCandidates(infos, policy);
        ModeSetting want;
        std::string setting = s.outputSetting(o->name, "mode");
        if (!setting.empty()) {
            int idx = parseModeSetting(setting, want) ? findMode(infos, want) : -1;
            if (idx >= 0) {
                cands.erase(std::remove(cands.begin(), cands.end(), size_t(idx)), cands.end());
                cands.insert(cands.begin(), size_t(idx));
            } else {
                wlr_log(WLR_ERROR, "%s: session.screen0.output.%s.mode: %s is not a mode of this monitor",
                        o->name, o->name, setting.c_str());
            }
        }
        for (size_t idx : cands) {
            wlr_output_state_set_mode(&st, list[idx]);
            // the scale for this mode: the setting, else from the monitor's size
            wlr_output_state_set_scale(&st, static_cast<float>(s.scaleFor(o, list[idx]->width, list[idx]->height)));
            if (!wlr_output_test_state(o, &st)) {
                wlr_log(WLR_INFO, "%s: mode %s not usable, trying the next one", o->name,
                        describeMode(infos[idx]).c_str());
                continue;
            }
            if (wlr_output_commit_state(o, &st)) {
                committed = true;
                wlr_log(WLR_INFO, "%s: using %s (preferred: %s), %d x %d mm, scale %.2f", o->name,
                        describeMode(infos[idx]).c_str(), preferred.empty() ? "none" : preferred.c_str(),
                        o->phys_width, o->phys_height, o->scale);
                break;
            }
        }
    }
    if (!committed)
        wlr_log(WLR_ERROR, "%s: no usable mode found", o->name);
    wlr_output_state_finish(&st);

    m_frame.connect(&o->events.frame, [this](void *) {
        if (!sceneOutput)
            return;
        m_frameEventNs = monotonicNs();
        server.applyPendingResize();
        server.drawPendingUi(); // in this frame
        commitFrame();
        timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        wlr_scene_output_send_frame_done(sceneOutput, &now);
        server.cursorFrameDone(&now);
        server.hiddenSurfacesFrameDone(&box, &now);
    });
    // A commit that disables the output or changes its mode or format makes
    // wlroots destroy the swapchain while it applies it, before the commit
    // event: let go of our frame first (also when HDR goes on or off: a
    // frame drawn for the other color encoding is not shown again). Held past that, the scene's damage
    // ring kept a buffer the swapchain freed, and writing to it crashed
    // when the monitor went away.
    m_precommit.connect(&o->events.precommit, [this](void *data) {
        const wlr_output_state *st = static_cast<wlr_output_event_precommit *>(data)->state;
        if (st->committed &
            (WLR_OUTPUT_STATE_ENABLED | WLR_OUTPUT_STATE_MODE | WLR_OUTPUT_STATE_RENDER_FORMAT |
             WLR_OUTPUT_STATE_IMAGE_DESCRIPTION)) {
            holdShownBuffer(nullptr);
            // a frame kept for the GPU is for the old buffers: drawn anew
            if (m_waiting) {
                dropWaiting();
                wlr_output_schedule_frame(wlr);
            }
        }
    });
    m_commit.connect(&o->events.commit, [this](void *data) {
        const wlr_output_state *st = static_cast<wlr_output_event_commit *>(data)->state;
        if ((st->committed & WLR_OUTPUT_STATE_ENABLED) && !st->enabled)
            holdShownBuffer(nullptr);
        else if (st->committed & WLR_OUTPUT_STATE_BUFFER)
            // only a frame of our own (rendered into the output's
            // swapchain): a client's buffer shown directly (direct
            // scan-out) is its own, gone with it; held past it, the
            // release corrupted memory when its monitor went away
            holdShownBuffer(wlr->swapchain && wlr_swapchain_has_buffer(wlr->swapchain, st->buffer) ? st->buffer
                                                                                              : nullptr);
    });
    // the refreshes: how evenly they came (held steady, a late one is a
    // slower refresh)
    m_present.connect(&o->events.present, [this](void *data) {
        auto *ev = static_cast<wlr_output_event_present *>(data);
        if (!ev->presented)
            return;
        int64_t when = int64_t(ev->when.tv_sec) * 1000000000 + ev->when.tv_nsec;
        int64_t period = wlr->refresh > 0 ? int64_t(1000000000000LL / wlr->refresh) : 0;
        bool steady = server.adaptiveSyncPlan(this).steady &&
                      (wlr->adaptive_sync_status == WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED || server.testOutputVrr);
        if (auto late = refresh.presented(ev->commit_seq, when, period, steady))
            FBWL_TRACE(Frame, "%s: late refresh %.2f ms (%s): frame event %.2f ms, commit %.2f ms after the refresh before: %s",
                       name().c_str(), late->gapNs / 1e6, late->repeat ? "a repeat" : "rendered",
                       late->frameEventAfterNs / 1e6, late->commitAfterNs / 1e6, RefreshStats::causeText(late->cause));
    });
    m_requestState.connect(&o->events.request_state, [this](void *data) {
        auto *ev = static_cast<wlr_output_event_request_state *>(data);
        wlr_output_commit_state(wlr, ev->state);
        server.outputLayoutChanged();
    });
    m_destroy.connect(&o->events.destroy, [this](void *) {
        server.outputGone(this);
        server.outputs.remove(this);
        delete this;
    });

    background = std::make_unique<SceneImage>(s.bgTree);
    float black[4] = {0, 0, 0, 1};
    backgroundRect = wlr_scene_rect_create(s.bgTree, 0, 0, black);
    wlr_scene_node_lower_to_bottom(&backgroundRect->node);

    // session.screen0.output.<name>.position, else beside the others
    int px, py;
    wlr_output_layout_output *lo = parsePosition(s.outputSetting(o->name, "position"), px, py)
                                       ? wlr_output_layout_add(s.outputLayout, o, px, py)
                                       : wlr_output_layout_add_auto(s.outputLayout, o);
    sceneOutput = wlr_scene_output_create(s.scene, o);
    wlr_scene_output_layout_add_output(s.sceneLayout, lo, sceneOutput);
    // its transform and adaptive sync (the mode and scale are set above);
    // plugged in again: all of it again
    s.m_appliedOutput.erase(o->name);
    s.applyOutputSettings(this, false);
    updateBox();
}

std::vector<ModeInfo> Output::modeInfos(std::vector<wlr_output_mode *> *list) const {
    std::vector<ModeInfo> infos;
    wlr_output_mode *m;
    wl_list_for_each(m, &wlr->modes, link) {
        infos.push_back({m->width, m->height, m->refresh, m->preferred});
        if (list)
            list->push_back(m);
    }
    return infos;
}

ModeInfo Output::currentMode() const { return {wlr->width, wlr->height, wlr->refresh, false}; }

bool Output::hdrMonitorCan() const {
    return (wlr->supported_transfer_functions & WLR_COLOR_TRANSFER_FUNCTION_ST2084_PQ) &&
           (wlr->supported_primaries & WLR_COLOR_NAMED_PRIMARIES_BT2020);
}

bool Output::hdrRendererCan() const { return wlr->renderer && wlr->renderer->features.output_color_transform; }

bool Output::hdrOn() const {
    return wlr->image_description && wlr->image_description->transfer_function == WLR_COLOR_TRANSFER_FUNCTION_ST2084_PQ;
}

void Output::applyHdr(bool wanted) {
    HdrPlan p = hdrPlanFor(wanted);
    if (p.blocker != HdrBlocker::None && p.blocker != m_hdrBlockerSaid)
        wlr_log(WLR_INFO, "%s: HDR: %s", wlr->name, hdrBlockerText(p.blocker));
    m_hdrBlockerSaid = p.blocker;
    m_hdrWanted = p.on;
    hdrRefused = false; // the setting changed: tried again
    if (m_hdrWanted != hdrOn())
        wlr_output_schedule_frame(wlr);
}

// HDR in a frame's state: a 10 bit format (PQ in 8 bit bands) with PQ in
// BT.2020; off: the format it had before (SDR) and no image description.
// A reconfiguration: the link's colour depth and encoding change, and a
// driver may need a modeset for it (Intel refused it without: "Invalid
// argument"; NVIDIA switches without one). wlroots allows one only for a
// mode or on/off by itself.
static void setHdrState(wlr_output_state &st, bool on, uint32_t format) {
    st.allow_reconfiguration = true;
    wlr_output_state_set_render_format(&st, format);
    if (on) {
        wlr_output_image_description d{};
        d.primaries = WLR_COLOR_NAMED_PRIMARIES_BT2020;
        d.transfer_function = WLR_COLOR_TRANSFER_FUNCTION_ST2084_PQ;
        wlr_output_state_set_image_description(&st, &d);
    } else {
        wlr_output_state_set_image_description(&st, nullptr);
    }
}

// The 10 bit format for HDR that the monitor's plane, the renderer and the
// driver take with the image description: each tried (a swapchain made and
// the commit tested, as the switch would be); 0: none. Graphics cards
// differ in which they have (NVIDIA: not always XRGB).
uint32_t Output::hdrFormat() const {
    for (uint32_t f : {uint32_t(DRM_FORMAT_XRGB2101010), uint32_t(DRM_FORMAT_XBGR2101010)}) {
        wlr_output_state st;
        wlr_output_state_init(&st);
        setHdrState(st, true, f);
        bool ok = wlr_output_test_state(wlr, &st);
        wlr_output_state_finish(&st);
        if (ok)
            return f;
    }
    return 0;
}

bool Output::applyMode(const ModeInfo &want) {
    std::vector<wlr_output_mode *> list;
    std::vector<ModeInfo> infos = modeInfos(&list);
    wlr_output_state st;
    wlr_output_state_init(&st);
    if (list.empty()) {
        // nested and headless outputs: any size
        wlr_output_state_set_custom_mode(&st, want.width, want.height, want.refresh);
    } else {
        int idx = findMode(infos, {want.width, want.height, want.refresh});
        if (idx < 0) {
            wlr_output_state_finish(&st);
            return false;
        }
        wlr_output_state_set_mode(&st, list[idx]);
    }
    // the automatic scale is for a resolution: the new one's with it (a
    // set scale stays as it is)
    double set;
    if (!server.scaleSetting(set))
        wlr_output_state_set_scale(&st, static_cast<float>(server.scaleFor(wlr, want.width, want.height)));
    bool ok = wlr_output_test_state(wlr, &st) && wlr_output_commit_state(wlr, &st);
    wlr_output_state_finish(&st);
    if (ok)
        wlr_log(WLR_INFO, "%s: mode %s", wlr->name, describeMode(currentMode()).c_str());
    return ok;
}

Output::~Output() {
    m_present.disconnect();
    dropWaiting(); // its buffer, before the swapchain goes
    m_precommit.disconnect();
    m_commit.disconnect();
    holdShownBuffer(nullptr);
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
    if (!lockBlank && server.locked) {
        // a monitor that comes while locked (or back after a suspend) shows nothing of the
        // session until the lock screen is on it too
        float black[4] = {0, 0, 0, 1};
        lockBlank = wlr_scene_rect_create(server.lockTree, box.width, box.height, black);
        wlr_scene_node_lower_to_bottom(&lockBlank->node);
    }
    if (lockBlank) {
        wlr_scene_node_set_position(&lockBlank->node, box.x, box.y);
        wlr_scene_rect_set_size(lockBlank, box.width, box.height);
    }
}

// Like wlr_scene_output_commit, with the adaptive sync change in the same
// commit (a separate one could fail on DRM while the frame's page flip is
// pending). Held steady (adaptive sync on, the desktop at the highest
// rate), a refresh with nothing new gets the shown frame again
// (repeatShownFrame): every page flip brings the next frame event, so the
// monitor gets a frame at every refresh.
struct Output::Waiting {
    wlr_drm_syncobj_timeline_waiter waiter{};
    bool waiting = false; // the waiter set up
    wlr_output_state state{};
    bool haveState = false;
    bool ready = false;
    int refreshes = 0; // repeated meanwhile
    ~Waiting() {
        if (waiting)
            wlr_drm_syncobj_timeline_waiter_finish(&waiter);
        if (haveState)
            wlr_output_state_finish(&state);
    }
    static void onReady(wlr_drm_syncobj_timeline_waiter *wt) {
        auto *w = reinterpret_cast<Waiting *>(reinterpret_cast<char *>(wt) - offsetof(Waiting, waiter));
        w->ready = true; // committed at the next refresh
    }
};

// Like wlr_scene_output_commit, with the adaptive sync change in the same
// commit (a separate one could fail on DRM while the frame's page flip is
// pending). Held steady (adaptive sync on, the desktop at the highest
// rate), a refresh gets the shown frame again (repeatShownFrame) when
// there is nothing new, and while a new one is still being drawn by the
// GPU (nextFrameStep): every page flip brings the next frame event, so the
// monitor gets a frame at every refresh, none of them late.
AdaptiveSyncMode Output::adaptiveSyncModeCached() const {
    // generation 0 is never current: the first call works it out
    uint64_t g = server.config.generation();
    if (m_syncModeGeneration != g) {
        m_syncMode = server.adaptiveSyncMode(name());
        m_syncModeGeneration = g;
    }
    return m_syncMode;
}

void Output::commitFrame() {
    AdaptiveSyncPlan plan = server.adaptiveSyncPlan(this);
    bool has = wlr->adaptive_sync_status == WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED;
    if (plan.enabled && !has && !wlr->adaptive_sync_supported && !adaptiveSyncRefused) {
        wlr_log(WLR_INFO, "%s: no adaptive sync (the monitor or the graphics card cannot)", name().c_str());
        adaptiveSyncRefused = true;
    }
    // HDR switched on or off: a frame of its own, drawn for it (adaptive
    // sync in the frame after)
    bool hdrSwitch = m_hdrWanted != hdrOn() && !hdrRefused && wlr->enabled;
    bool vrr = !hdrSwitch && plan.enabled != has && !adaptiveSyncRefused;
    bool wantsTearing = server.tearingClient(this) != nullptr;
    if (!wantsTearing)
        tearingRefused = false; // asked for again the next time
    // without adaptive sync the rate is fixed anyway
    bool vrrOn = has || server.testOutputVrr;
    FrameSituation fs;
    fs.steady = plan.steady && vrrOn && wlr->enabled && !vrr && !hdrSwitch && !wantsTearing;
    fs.haveShown = m_shownBuffer != nullptr;
    fs.needsFrame = vrr || hdrSwitch || wlr_scene_output_needs_frame(sceneOutput);
    fs.waiting = m_waiting != nullptr;
    fs.waitingReady = m_waiting && m_waiting->ready;
    switch (nextFrameStep(fs)) {
    case FrameStep::Idle:
        return;
    case FrameStep::Repeat:
        if (m_waiting)
            ++m_waiting->refreshes;
        if (m_shownBuffer)
            repeatShownFrame();
        else
            wlr_output_schedule_frame(wlr); // a client's buffer shown directly: from the scene again
        return;
    case FrameStep::CommitWaiting:
        commitWaiting();
        return;
    case FrameStep::Render:
    case FrameStep::RenderAndWait:
        break;
    }
    wlr_output_state st;
    wlr_output_state_init(&st);
    if (hdrSwitch) {
        // on: a 10 bit format the card takes for it (tested), the SDR one
        // kept to go back to; none: refused, the frames go on in SDR
        uint32_t format = m_sdrFormat;
        if (m_hdrWanted) {
            format = hdrFormat();
            if (!format) {
                wlr_log(WLR_ERROR, "%s: HDR: no 10 bit format for this monitor and graphics card", name().c_str());
                hdrRefused = true;
                wlr_output_state_finish(&st);
                wlr_output_schedule_frame(wlr);
                return;
            }
            m_sdrFormat = wlr->render_format;
        }
        setHdrState(st, m_hdrWanted, format); // the scene draws the frame for it
    }
    if (!wlr_scene_output_build_state(sceneOutput, &st, nullptr)) {
        wlr_output_state_finish(&st);
        if (hdrSwitch) {
            // not drawn for it (a swapchain in its format): refused, not
            // tried at every frame again (the screen would freeze)
            wlr_log(WLR_ERROR, "%s: HDR could not be switched %s: no frame for it", name().c_str(),
                    m_hdrWanted ? "on" : "off");
            hdrRefused = true;
            wlr_output_schedule_frame(wlr);
        }
        return;
    }
    if (hdrSwitch) {
        if (commitState(st, false, false, false)) {
            char *fmt = drmGetFormatName(wlr->render_format);
            wlr_log(WLR_INFO, "%s: HDR %s (%s)", name().c_str(), m_hdrWanted ? "on, PQ, BT.2020" : "off",
                    fmt ? fmt : "?");
            free(fmt);
        } else {
            // its frame was drawn for it: the next one without
            wlr_log(WLR_ERROR, "%s: HDR could not be switched %s", name().c_str(), m_hdrWanted ? "on" : "off");
            hdrRefused = true;
            wlr_output_schedule_frame(wlr);
        }
        wlr_output_state_finish(&st);
        return;
    }
    // held steady and drawn by the GPU (a render fence): kept until it is
    // done, the shown frame again now
    if (fs.steady && fs.haveShown && st.wait_timeline && (st.committed & WLR_OUTPUT_STATE_BUFFER)) {
        auto w = std::make_unique<Waiting>();
        w->waiting = wlr_drm_syncobj_timeline_waiter_init(&w->waiter, st.wait_timeline, st.wait_point, 0,
                                                          server.loop, Waiting::onReady);
        if (w->waiting) {
            w->state = st; // its buffer, damage and fence: the waiting frame's now
            w->haveState = true;
            m_waiting = std::move(w);
            ++deferred;
            repeatShownFrame();
            return;
        }
        // no waiter: as before, the monitor waits for it
    }
    commitState(st, vrr, plan.enabled, wantsTearing);
    wlr_output_state_finish(&st);
}

bool Output::commitState(wlr_output_state &st, bool vrr, bool enabled, bool wantsTearing) {
    if (vrr)
        wlr_output_state_set_adaptive_sync_enabled(&st, enabled);
    // a tearing page flip needs a new buffer (a frame of its own)
    bool tear = wantsTearing && !tearingRefused && (st.committed & WLR_OUTPUT_STATE_BUFFER);
    st.tearing_page_flip = tear;
    bool ok = wlr_output_commit_state(wlr, &st);
    if (tear && !ok) {
        wlr_log(WLR_INFO, "%s: tearing page flips refused: the frames wait for the refresh", name().c_str());
        tearingRefused = true;
        tear = false;
        st.tearing_page_flip = false;
        ok = wlr_output_commit_state(wlr, &st);
    }
    if (vrr && !ok) {
        wlr_log(WLR_ERROR, "%s: adaptive sync could not be switched %s", name().c_str(), enabled ? "on" : "off");
        adaptiveSyncRefused = true;
        st.committed &= ~WLR_OUTPUT_STATE_ADAPTIVE_SYNC_ENABLED;
        ok = wlr_output_commit_state(wlr, &st);
    } else if (vrr) {
        wlr_log(WLR_INFO, "%s: adaptive sync %s", name().c_str(), enabled ? "on" : "off");
    }
    lastTearing = ok && tear;
    if (ok) {
        ++frames;
        refresh.committed(wlr->commit_seq, false, m_frameEventNs, monotonicNs());
    }
    return ok;
}

void Output::commitWaiting() {
    std::unique_ptr<Waiting> w = std::move(m_waiting);
    FBWL_TRACE(Frame, "%s: a frame waited %d refresh(es) for the GPU", name().c_str(), w->refreshes);
    if (!commitState(w->state, false, false, false)) {
        // not any more (its mode changed): a new frame from the scene
        wlr_output_schedule_frame(wlr);
    }
}

void Output::dropWaiting() {
    m_waiting.reset();
}

void Output::repeatShownFrame() {
    wlr_output_state st;
    wlr_output_state_init(&st);
    wlr_output_state_set_buffer(&st, m_shownBuffer);
    pixman_region32_t none; // nothing changed on it
    pixman_region32_init(&none);
    wlr_output_state_set_damage(&st, &none);
    pixman_region32_fini(&none);
    bool ok = wlr_output_commit_state(wlr, &st);
    wlr_output_state_finish(&st);
    if (ok) {
        ++frames;
        ++repeats;
        refresh.committed(wlr->commit_seq, true, m_frameEventNs, monotonicNs());
        return;
    }
    // not any more (its mode changed): a new frame from the scene
    holdShownBuffer(nullptr);
    wlr_output_schedule_frame(wlr);
}

void Output::holdShownBuffer(wlr_buffer *b) {
    if (b == m_shownBuffer)
        return;
    if (b)
        wlr_buffer_lock(b);
    if (m_shownBuffer)
        wlr_buffer_unlock(m_shownBuffer);
    m_shownBuffer = b;
}

void Output::adaptiveSyncSettingChanged() {
    adaptiveSyncRefused = false;
    wlr_output_schedule_frame(wlr);
}

} // namespace fbwl
