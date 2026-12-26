// InputConfig.hh - keyboard and pointer settings from init-wayland, with
// the environment variables and the system configuration as fallbacks.
//
//   session.keyboard.layout / .variant / .model / .options   XKB rule names
//   session.keyboard.keymapFile                              a whole XKB keymap
//   session.keyboard.repeatRate / .repeatDelay               keys per second, ms
//   session.pointer.*   and   session.touchpad.*  (libinput):
//     accelSpeed (-1..1), accelProfile (adaptive|flat), naturalScroll,
//     leftHanded; touchpads also tap, disableWhileTyping, clickMethod
//     (buttonareas|clickfinger). Touchpad settings that are not set come
//     from session.pointer.*.
//
// Pure functions: the compositor applies the result to its devices.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "KeyboardConfig.hh"

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fbwl {

// a setting by name ("" when not set)
using SettingLookup = std::function<std::string(const std::string &)>;
// an environment variable (nullptr or "" when not set)
using EnvLookup = std::function<const char *(const char *)>;

struct KeyboardSettings {
    KeyboardConfig xkb;    // empty fields: libxkbcommon's defaults
    std::string source;    // where the layout comes from: init-wayland, environment, system, default
    std::string keymapFile; // when set, used instead of the rule names
    int repeatRate = 25;   // keys per second, 0: no repeat
    int repeatDelay = 600; // ms before the repeat starts
};

// session.keyboard.* first, then XKB_DEFAULT_* and FBWL_REPEAT_RATE/DELAY,
// then the system's layout (/etc/default/keyboard). A variant goes with the
// layout it came with. Rate 0..200, delay 100..5000 (clamped).
KeyboardSettings resolveKeyboard(const SettingLookup &cfg, const EnvLookup &env, const KeyboardConfig &system);

struct PointerSettings {
    // unset: the device's default
    std::optional<double> accelSpeed;  // -1..1
    std::optional<bool> flatAccel;     // accelProfile flat (true) or adaptive (false)
    std::optional<bool> naturalScroll;
    std::optional<bool> leftHanded;
    // touchpads only
    std::optional<bool> tap;
    std::optional<bool> disableWhileTyping;
    std::optional<bool> clickFinger;   // clickMethod clickfinger (true) or buttonareas (false)
};

// session.pointer.* (mice and trackballs), or for a touchpad
// session.touchpad.* with session.pointer.* for what is not set there.
// A touchpad taps and stops while typing unless told otherwise;
// FBWL_NATURAL_SCROLL still turns natural scrolling on when nothing says.
// Invalid values are ignored (unset).
PointerSettings resolvePointer(const SettingLookup &cfg, const EnvLookup &env, bool touchpad);

// The layouts XKB knows (rules/evdev.lst: "! layout" and "! variant"),
// sorted by name; each with its variants (code, name), sorted by name. Not
// "custom" (a user-defined layout file's place).
struct XkbLayoutInfo {
    std::string code, name;
    std::vector<std::pair<std::string, std::string>> variants;
};
std::vector<XkbLayoutInfo> parseXkbLayoutList(const std::string &text);
// $XKB_CONFIG_ROOT/rules/evdev.lst, else /usr/share/X11/xkb/rules/evdev.lst
std::string xkbLayoutListPath();

// The layout and variant settings ("se,us" and ",intl") with a layout
// added at the end / the one at `index` removed; the variants stay in step
// (empty when none has one).
void addKeyboardLayout(std::string &layouts, std::string &variants, const std::string &code,
                       const std::string &variant);
void removeKeyboardLayout(std::string &layouts, std::string &variants, size_t index);
// XKB has at most 4 layouts at a time
constexpr size_t kMaxKeyboardLayouts = 4;

// The short name of layout `index` for the toolbar: its code from the
// comma separated layout setting ("se,us": se, us), with its variant when
// another layout has the same code ("us,us" + ",intl": us, us(intl));
// beyond the setting (a keymapFile) `fallback`, the keymap's own name.
std::string layoutShortName(const std::string &layouts, const std::string &variants, size_t index,
                            const std::string &fallback);

} // namespace fbwl
