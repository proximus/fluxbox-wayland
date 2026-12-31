// VolumeSlider.hh - the volume tool's slider (a left click on the tool):
// a vertical bar in the menu's style that pops up at the tool, the level
// above it and a speaker under it that mutes. A press on the bar or a
// drag sets the volume, the wheel and Up/Down change it by 5 %; a click
// elsewhere (on the tool too), Escape or Return closes it.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "IconTheme.hh"
#include "wlr.hh"

#include <cstdint>
#include <memory>
#include <string>

namespace fbwl {

class Server;
class SceneImage;

class VolumeSlider {
public:
    explicit VolumeSlider(Server &s);
    ~VolumeSlider();
    VolumeSlider(const VolumeSlider &) = delete;
    VolumeSlider &operator=(const VolumeSlider &) = delete;

    // next to `tool` (the tool's box, layout coordinates): above it when
    // it is in the lower half of its monitor, else under it, centred on x;
    // beside (a vertical toolbar): right of it in the left half, else left
    // of it, centred on y
    void show(const wlr_box &tool, int x, int y, bool beside);
    void hide();
    bool visible() const { return m_visible; }
    bool contains(double lx, double ly) const;
    bool onTool(double lx, double ly) const; // the tool it came from
    bool dragging() const { return m_dragging; }

    void press(double lx, double ly); // a press in it: the bar or the speaker
    void motion(double ly);           // while dragging
    void release();
    void scroll(int steps);           // the wheel, negative up: louder
    bool handleKey(uint32_t sym);
    void drawPending(); // the drawing asked for (Server::drawPendingUi)
    void update(); // the level changed (Audio::changed)
    // _volumeslider: "shown=1\tlevel=45\tmuted=0\tgeom=x,y,WxH\tbar=x,top,bottom\tspeaker=x,y\tdraws=N"
    std::string describe() const;

private:
    struct Layout {
        int pad = 0, fh = 0, inner = 0, knobW = 0, knobH = 0, barW = 0, barLen = 0, icon = 0;
        int W = 0, H = 0;
        int barTop = 0, barBottom = 0, iconTop = 0; // inside the popup
    };
    Layout layout() const;
    int level() const; // shown: the one asked for until it is read back
    bool muted() const;
    int levelAt(double ly) const;
    void set(int percent);
    // asks for a drawing, done at most once a frame (drawPending): dragged,
    // a pointer event each millisecond is one drawing a frame
    void render();
    void draw();
    bool m_drawPending = false;
    uint64_t m_draws = 0;

    Server &m_server;
    wlr_scene_tree *m_tree = nullptr;
    std::unique_ptr<SceneImage> m_image;
    bool m_visible = false, m_dragging = false;
    int m_x = 0, m_y = 0;
    wlr_box m_tool{};
    int m_asked = -1; // the level asked for, -1: as read
    SurfacePtr m_icon;
    std::string m_iconKey;
};

} // namespace fbwl
