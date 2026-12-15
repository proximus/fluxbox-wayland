// KeyboardConfig.hh - the system keyboard layout (as used by X11).
//
// On X11 the X server picks up the layout configured for the system
// (Debian/Ubuntu: /etc/default/keyboard, systemd-localed:
// /etc/X11/xorg.conf.d/00-keyboard.conf). A wayland compositor has to do
// that itself.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <string>

namespace fbwl {

struct KeyboardConfig {
    std::string model, layout, variant, options;
    bool empty() const { return model.empty() && layout.empty() && variant.empty() && options.empty(); }
};

// /etc/default/keyboard: XKBMODEL="pc105" XKBLAYOUT="se" ...
KeyboardConfig parseDefaultKeyboard(const std::string &text);
// Section "InputClass" with Option "XkbLayout" "se" ...
KeyboardConfig parseXorgKeyboardConf(const std::string &text);
// Reads the system configuration, first file found wins.
KeyboardConfig systemKeyboardConfig();

} // namespace fbwl
