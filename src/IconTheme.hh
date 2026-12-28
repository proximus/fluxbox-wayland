// IconTheme.hh - finding icons by name in freedesktop icon themes (for the
// system tray), following the Icon Theme Specification: the theme, the
// themes it inherits, hicolor, then /usr/share/pixmaps.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "Image.hh"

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

// An icon of the theme (findIconWithFallbacks) at px x px; a symbolic one in
// the colour `rgb` (its shape from the alpha). Null when there is none.
SurfacePtr loadThemedIcon(const std::string &name, int px, const std::string &theme,
                          const std::vector<std::string> &extraDirs, const double rgb[3]);

// --- application icons (window icons when the window gives none) ---------

// The directories with desktop entries, in lookup order: $XDG_DATA_HOME,
// $XDG_DATA_DIRS, then those of snap and flatpak, each + "/applications".
std::vector<std::string> applicationDirs();

// The Icon= of an application's desktop entry, found by its app id (X11:
// WM_CLASS class) or instance name: <id>.desktop, the entry whose
// StartupWMClass is it, or whose id ends in ".<id>" (org.gnome.Nautilus
// for "nautilus"); case does not matter. "" when there is none. The
// directories are read once (see clearDesktopEntryCache).
std::string desktopEntryIcon(const std::string &appId, const std::string &instance,
                             const std::vector<std::string> &dirs = applicationDirs());
void clearDesktopEntryCache();

// The icon file of an application: its desktop entry's icon, else the
// app id and instance name as icon names (also in lower case); "" if none.
std::string findAppIcon(const std::string &appId, const std::string &instance, int size, int scale,
                        const std::string &theme, const std::vector<std::string> &bases = iconBaseDirs(),
                        const std::vector<std::string> &appDirs = applicationDirs());

} // namespace fbwl
