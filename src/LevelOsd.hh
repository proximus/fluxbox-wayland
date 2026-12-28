// LevelOsd.hh - the on-screen level of the volume and brightness keys: a
// label ("Volume 45%", "Muted") over a bar, in the menu's style, low in
// the middle of the monitor under the pointer; gone a moment after the
// last change.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "wlr.hh"

#include <memory>
#include <string>

namespace fbwl {

class Server;
class SceneImage;

class LevelOsd {
public:
    explicit LevelOsd(Server &s);
    ~LevelOsd();
    LevelOsd(const LevelOsd &) = delete;
    LevelOsd &operator=(const LevelOsd &) = delete;

    // percent 0..100; muted: the bar empty, the label says so
    void show(const std::string &label, int percent, bool muted = false);
    void hide();
    std::string describe() const; // _osd: "shown=1\tlabel=...\tlevel=45\tmuted=0"

private:
    Server &m_server;
    wlr_scene_tree *m_tree = nullptr;
    std::unique_ptr<SceneImage> m_image;
    wl_event_source *m_timer = nullptr;
    bool m_shown = false;
    std::string m_label;
    int m_percent = 0;
    bool m_muted = false;
};

} // namespace fbwl
