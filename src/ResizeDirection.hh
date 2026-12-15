// ResizeDirection.hh - which edges "StartResizing <arg>" resizes.
//
// A port of FluxboxWindow::getResizeDirection() and the argument parsing of
// fluxbox' StartResizingCmd, so key bindings behave exactly as on X11.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <cstdint>
#include <string>

namespace fbwl {

// identical to wlroots' enum wlr_edges
enum ResizeEdge : uint32_t {
    EDGE_NONE = 0,
    EDGE_TOP = 1,
    EDGE_BOTTOM = 2,
    EDGE_LEFT = 4,
    EDGE_RIGHT = 8,
};

// `args` is everything after "StartResizing" ("NearestCornerOrEdge 50 30",
// "bottomright", ...). (x, y) is the pointer relative to the frame's top
// left corner, w x h the frame size. An empty `args` returns `fallback`.
uint32_t resizeEdgesFor(const std::string &args, int x, int y, int w, int h,
                        uint32_t fallback = EDGE_BOTTOM | EDGE_RIGHT);

} // namespace fbwl
