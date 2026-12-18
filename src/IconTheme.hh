// IconTheme.hh - finding icons by name in freedesktop icon themes (for the
// system tray), following the Icon Theme Specification: the theme, the
// themes it inherits, hicolor, then /usr/share/pixmaps.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <string>
#include <vector>

namespace fbwl {

// The base directories icon themes are in, in lookup order:
// ~/.icons, $XDG_DATA_HOME/icons, $XDG_DATA_DIRS/icons.
std::vector<std::string> iconBaseDirs();

// The file of icon `name` (no extension; an absolute path is returned as
// is if it exists) for `size` pixels at `scale`, from `theme` (its parents,
// hicolor), or "". `extra` are directories an application gives (the
// tray's IconThemePath): searched first, as a theme base and flat.
std::string findIcon(const std::string &name, int size, int scale, const std::string &theme,
                     const std::vector<std::string> &extra = {},
                     const std::vector<std::string> &bases = iconBaseDirs());

// Like GTK: `name`, then `name`-symbolic, then the generic names (the last
// "-part" removed: network-wireless-signal-ok -> network-wireless-signal ->
// ...), each also as -symbolic.
std::string findIconWithFallbacks(const std::string &name, int size, int scale, const std::string &theme,
                                  const std::vector<std::string> &extra = {},
                                  const std::vector<std::string> &bases = iconBaseDirs());
// a symbolic icon (drawn in the text colour): its file name ends in -symbolic
bool isSymbolicIcon(const std::string &path);

} // namespace fbwl
