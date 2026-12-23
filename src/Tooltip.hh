// Tooltip.hh - the whole title of an iconbar button or a tab whose text is
// cut off, after session.screen0.tooltipDelay ms with the pointer on it
// (fluxbox' TooltipWindow; -1: never). In the menu's style, near the
// pointer; gone when it leaves, on a click and when the title changes.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "wlr.hh"

#include <memory>
#include <string>

namespace fbwl {

class Server;
class SceneImage;

class Tooltip {
public:
    explicit Tooltip(Server &s);
    ~Tooltip();
    Tooltip(const Tooltip &) = delete;
    Tooltip &operator=(const Tooltip &) = delete;

    // The pointer is on `key` (kind: what it is, an iconbar button or a tab),
    // whose text is cut off; `text` is all of it. key nullptr: on nothing
    // with a tooltip. The same key and text again changes nothing.
    void hover(const void *key, int kind, const std::string &text);
    // a click: gone, and not again until the pointer is on something else
    void click();
    void reconfigure(); // tooltipDelay
    bool shown() const { return m_shown; }
    std::string describe() const; // for the _tooltip test command

private:
    void show();
    void hide();

    Server &m_server;
    wlr_scene_tree *m_tree = nullptr;
    std::unique_ptr<SceneImage> m_image;
    wl_event_source *m_timer = nullptr;
    const void *m_key = nullptr;
    int m_kind = 0;
    std::string m_text;
    bool m_shown = false, m_clicked = false;
    int m_delay = 500;
    int m_x = 0, m_y = 0, m_w = 0, m_h = 0;
};

} // namespace fbwl
