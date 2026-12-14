// KeysParser.cc - parser for the fluxbox "keys" file.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "KeysParser.hh"
#include "StringUtil.hh"

#include <xkbcommon/xkbcommon.h>
#include <cctype>
#include <cstring>

namespace fbwl {

uint32_t keysymFromName(const std::string &name) {
    xkb_keysym_t s = xkb_keysym_from_name(name.c_str(), XKB_KEYSYM_NO_FLAGS);
    if (s == XKB_KEY_NoSymbol)
        s = xkb_keysym_from_name(name.c_str(), XKB_KEYSYM_CASE_INSENSITIVE);
    if (s == XKB_KEY_NoSymbol)
        return 0;
    return xkb_keysym_to_lower(s);
}

namespace {

bool parseModifier(const std::string &lt, unsigned &mods) {
    static const struct { const char *n; unsigned m; } table[] = {
        {"shift", MOD_SHIFT}, {"lock", MOD_LOCK}, {"control", MOD_CONTROL},
        {"ctrl", MOD_CONTROL}, {"mod1", MOD_MOD1}, {"alt", MOD_MOD1},
        {"mod2", MOD_MOD2}, {"mod3", MOD_MOD3}, {"mod4", MOD_MOD4},
        {"super", MOD_MOD4}, {"mod5", MOD_MOD5}, {"none", 0},
    };
    for (auto &e : table) {
        if (lt == e.n) {
            mods |= e.m;
            return true;
        }
    }
    return false;
}

bool parseContext(const std::string &lt, unsigned &ctx) {
    static const struct { const char *n; unsigned c; } table[] = {
        {"ondesktop", CTX_DESKTOP}, {"onwindow", CTX_WINDOW}, {"ontitlebar", CTX_TITLEBAR},
        {"ontab", CTX_TAB}, {"ontoolbar", CTX_TOOLBAR}, {"onwindowborder", CTX_WINDOWBORDER},
        {"onleftgrip", CTX_LEFTGRIP}, {"onrightgrip", CTX_RIGHTGRIP}, {"onslit", CTX_SLIT},
        {"oniconbutton", CTX_ICONBUTTON}, {"oniconbar", CTX_ICONBUTTON},
    };
    for (auto &e : table) {
        if (lt == e.n) {
            ctx |= e.c;
            return true;
        }
    }
    return false;
}

bool parseMouse(const std::string &lt, KeyStep &st) {
    struct { const char *p; KeyStep::Type t; } table[] = {
        {"mouse", KeyStep::MousePress}, {"click", KeyStep::MouseClick},
        {"move", KeyStep::MouseMove}, {"release", KeyStep::MouseRelease},
    };
    for (auto &e : table) {
        size_t n = strlen(e.p);
        if (lt.size() > n && lt.compare(0, n, e.p) == 0) {
            auto b = toInt(lt.substr(n));
            if (!b || *b < 1 || *b > 31)
                return false;
            st.type = e.t;
            st.button = *b;
            return true;
        }
    }
    return false;
}

} // namespace

KeysParseResult parseKeys(const std::string &text) {
    KeysParseResult res;
    size_t pos = 0;
    int lineno = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos)
            end = text.size();
        std::string line = trim(std::string_view(text).substr(pos, end - pos));
        pos = end + 1;
        ++lineno;
        if (line.empty() || line[0] == '#' || line[0] == '!')
            continue;

        KeyBinding kb;
        kb.line = lineno;
        KeyStep cur;
        bool have_key = false, ok = true, have_cmd = false;
        size_t i = 0;
        bool first = true;
        while (i < line.size()) {
            while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i])))
                ++i;
            if (i >= line.size())
                break;
            if (line[i] == ':') {
                kb.command = trim(std::string_view(line).substr(i + 1));
                have_cmd = true;
                break;
            }
            size_t b = i;
            while (i < line.size() && !std::isspace(static_cast<unsigned char>(line[i])))
                ++i;
            std::string tok = line.substr(b, i - b);
            // "mode:" prefix selects a key mode
            if (first && tok.size() > 1 && tok.back() == ':') {
                kb.mode = tok.substr(0, tok.size() - 1);
                first = false;
                continue;
            }
            // "Mod1 F1:Exec" (no space before the colon)
            std::string tail;
            if (size_t c = tok.find(':'); c != std::string::npos && c > 0) {
                tail = line.substr(b + c);
                tok = tok.substr(0, c);
                i = line.size();
            }
            first = false;
            std::string lt = toLower(tok);
            if (parseModifier(lt, cur.mods)) {
            } else if (parseContext(lt, cur.context)) {
            } else if (lt == "double") {
                cur.isDouble = true;
            } else if (parseMouse(lt, cur)) {
                kb.chain.push_back(cur);
                cur = KeyStep{};
                have_key = true;
            } else {
                uint32_t sym = keysymFromName(tok);
                if (sym) {
                    cur.type = KeyStep::Key;
                    cur.keysym = sym;
                } else if (auto code = toInt(tok); code && *code > 0 && *code < 256) {
                    cur.type = KeyStep::Key;
                    cur.keycode = static_cast<uint32_t>(*code);
                } else {
                    res.errors.push_back("line " + std::to_string(lineno) + ": unknown key '" + tok + "'");
                    ok = false;
                    break;
                }
                kb.chain.push_back(cur);
                cur = KeyStep{};
                have_key = true;
            }
            if (!tail.empty()) {
                kb.command = trim(std::string_view(tail).substr(1));
                have_cmd = true;
                break;
            }
        }
        if (!ok)
            continue;
        if (!have_key || !have_cmd) {
            res.errors.push_back("line " + std::to_string(lineno) + ": incomplete binding");
            continue;
        }
        res.bindings.push_back(std::move(kb));
    }
    return res;
}

} // namespace fbwl
