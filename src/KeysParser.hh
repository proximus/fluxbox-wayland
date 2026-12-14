// KeysParser.hh - parser for the fluxbox "keys" file.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace fbwl {

// X11 compatible modifier masks (identical to wlroots' WLR_MODIFIER_*)
enum Mod : unsigned {
    MOD_SHIFT = 1 << 0,
    MOD_LOCK = 1 << 1,
    MOD_CONTROL = 1 << 2,
    MOD_MOD1 = 1 << 3, // Alt
    MOD_MOD2 = 1 << 4, // NumLock
    MOD_MOD3 = 1 << 5,
    MOD_MOD4 = 1 << 6, // Super
    MOD_MOD5 = 1 << 7,
};
constexpr unsigned MOD_IGNORE = MOD_LOCK | MOD_MOD2; // caps & num lock

// Contexts ("OnDesktop", ...) as bit flags
enum Context : unsigned {
    CTX_NONE = 0,
    CTX_DESKTOP = 1 << 0,
    CTX_WINDOW = 1 << 1,
    CTX_TITLEBAR = 1 << 2,
    CTX_TAB = 1 << 3,
    CTX_TOOLBAR = 1 << 4,
    CTX_WINDOWBORDER = 1 << 5,
    CTX_LEFTGRIP = 1 << 6,
    CTX_RIGHTGRIP = 1 << 7,
    CTX_SLIT = 1 << 8,
    CTX_ICONBUTTON = 1 << 9,
    CTX_ANY = 0xffff,
};

struct KeyStep {
    enum Type { Key, MousePress, MouseClick, MouseMove, MouseRelease } type = Key;
    unsigned mods = 0;
    unsigned context = CTX_NONE; // CTX_NONE == global for keys, any for mouse
    uint32_t keysym = 0;         // lower cased keysym, 0 if keycode used
    uint32_t keycode = 0;        // X keycode (evdev + 8), 0 if keysym used
    int button = 0;
    bool isDouble = false;

    bool sameTrigger(const KeyStep &o) const {
        return type == o.type && mods == o.mods && context == o.context && keysym == o.keysym &&
               keycode == o.keycode && button == o.button && isDouble == o.isDouble;
    }
};

struct KeyBinding {
    std::string mode = "default";
    std::vector<KeyStep> chain; // key chain, usually one step
    std::string command;        // raw command text after ':'
    int line = 0;
};

struct KeysParseResult {
    std::vector<KeyBinding> bindings;
    std::vector<std::string> errors;
};

KeysParseResult parseKeys(const std::string &text);

// Resolves a keysym name the way fluxbox does (XStringToKeysym semantics,
// falling back to case insensitive lookup). Returns 0 when unknown.
uint32_t keysymFromName(const std::string &name);

} // namespace fbwl
