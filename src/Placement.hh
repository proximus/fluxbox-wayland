// Placement.hh - initial window placement strategies.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

namespace fbwl {

class Server;
class Window;

// Places `w` according to session.screen0.windowPlacement.
void placeWindow(Server &s, Window *w);

} // namespace fbwl
