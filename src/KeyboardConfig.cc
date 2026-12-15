// KeyboardConfig.cc - the system keyboard layout (as used by X11).
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "KeyboardConfig.hh"
#include "StringUtil.hh"

namespace fbwl {

namespace {
std::string unquote(std::string v) {
    v = trim(v);
    if (v.size() >= 2 && (v.front() == '"' || v.front() == '\'') && v.back() == v.front())
        v = v.substr(1, v.size() - 2);
    return v;
}
} // namespace

KeyboardConfig parseDefaultKeyboard(const std::string &text) {
    KeyboardConfig k;
    for (const auto &raw : split(text, '\n')) {
        std::string line = trim(raw);
        if (line.empty() || line[0] == '#')
            continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        std::string key = trim(line.substr(0, eq));
        if (key.rfind("export ", 0) == 0)
            key = trim(key.substr(7));
        std::string val = unquote(line.substr(eq + 1));
        if (key == "XKBMODEL")
            k.model = val;
        else if (key == "XKBLAYOUT")
            k.layout = val;
        else if (key == "XKBVARIANT")
            k.variant = val;
        else if (key == "XKBOPTIONS")
            k.options = val;
    }
    return k;
}

KeyboardConfig parseXorgKeyboardConf(const std::string &text) {
    KeyboardConfig k;
    for (const auto &raw : split(text, '\n')) {
        std::string line = trim(raw);
        if (line.empty() || line[0] == '#')
            continue;
        // Option "XkbLayout" "se"
        if (!startsWithI(line, "Option"))
            continue;
        size_t a = line.find('"');
        size_t b = a == std::string::npos ? a : line.find('"', a + 1);
        size_t c = b == std::string::npos ? b : line.find('"', b + 1);
        size_t d = c == std::string::npos ? c : line.find('"', c + 1);
        if (d == std::string::npos)
            continue;
        std::string key = toLower(line.substr(a + 1, b - a - 1));
        std::string val = line.substr(c + 1, d - c - 1);
        if (key == "xkbmodel")
            k.model = val;
        else if (key == "xkblayout")
            k.layout = val;
        else if (key == "xkbvariant")
            k.variant = val;
        else if (key == "xkboptions")
            k.options = val;
    }
    return k;
}

KeyboardConfig systemKeyboardConfig() {
    bool ok = false;
    std::string text = readFile("/etc/default/keyboard", &ok);
    if (ok) {
        KeyboardConfig k = parseDefaultKeyboard(text);
        if (!k.empty())
            return k;
    }
    for (const char *p : {"/etc/X11/xorg.conf.d/00-keyboard.conf", "/usr/share/X11/xorg.conf.d/00-keyboard.conf"}) {
        text = readFile(p, &ok);
        if (ok) {
            KeyboardConfig k = parseXorgKeyboardConf(text);
            if (!k.empty())
                return k;
        }
    }
    return {};
}

} // namespace fbwl
