// Keys.cc - key and mouse bindings at runtime.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Keys.hh"
#include "DefaultFiles.hh"
#include "Server.hh"
#include "StringUtil.hh"

#include <xkbcommon/xkbcommon-keysyms.h>

namespace fbwl {

// fluxbox' stock keys file with two changes for wayland: Mod1 F1 starts
// foot unless $FLUXBOX_TERMINAL is set (Mod1 F2's fbrun is the built-in run
// dialog, or $FLUXBOX_RUN), and dragging a border or the handle resizes the
// window ("StartResizing NearestCornerOrEdge": from the corner near a
// corner, otherwise from the nearest edge) instead of moving it. The text is
// data/defaults/keys, also what a new user gets in ~/.fluxbox/keys.
std::string Keys::defaultKeys() { return defaultFileText("keys"); }

bool Keys::load(const std::string &path) {
    m_path = path;
    m_modes.clear();
    m_chain = nullptr;
    m_mode = "default";
    errors.clear();
    bool ok = false;
    std::string text = readFile(path, &ok);
    if (!ok) {
        wlr_log(WLR_INFO, "keys file %s not found, using defaults", path.c_str());
        text = defaultKeys();
    }
    KeysParseResult r = parseKeys(text);
    errors = r.errors;
    for (const auto &e : r.errors)
        wlr_log(WLR_ERROR, "keys: %s", e.c_str());
    for (const auto &kb : r.bindings)
        add(kb);
    m_modes["default"]; // always exists
    m_defaults.children.clear();
    m_useDefaults = m_server.config.boolean("session.keyDefaults", true);
    for (const auto &kb : parseKeys(specialKeyDefaults()).bindings)
        add(kb, &m_defaults);
    return ok;
}

void Keys::add(const KeyBinding &kb, Node *into) {
    auto cmd = buildCommand(m_server, kb.command);
    if (!cmd) {
        errors.push_back("line " + std::to_string(kb.line) + ": bad command '" + kb.command + "'");
        wlr_log(WLR_ERROR, "keys: line %d: bad command '%s'", kb.line, kb.command.c_str());
        return;
    }
    Node *node = into ? into : &m_modes[kb.mode];
    for (size_t i = 0; i < kb.chain.size(); ++i) {
        KeyStep st = kb.chain[i];
        st.mods &= ~MOD_IGNORE;
        Node *found = nullptr;
        for (auto &c : node->children)
            if (c->step.sameTrigger(st))
                found = c.get();
        if (!found) {
            node->children.push_back(std::make_unique<Node>());
            found = node->children.back().get();
            found->step = st;
        } else if (i + 1 == kb.chain.size()) {
            // a later binding of the same key replaces the earlier one
            found->children.clear();
        }
        node = found;
    }
    node->cmd = std::move(cmd);
    node->text = kb.command;
}

bool Keys::keyMatches(const KeyStep &s, uint32_t keysym, uint32_t keycode, unsigned mods) {
    if (s.type != KeyStep::Key)
        return false;
    if (s.mods != (mods & ~MOD_IGNORE))
        return false;
    if (s.keycode)
        return s.keycode == keycode;
    return s.keysym == keysym;
}

void Keys::setMode(const std::string &mode) {
    m_mode = m_modes.count(mode) ? mode : "default";
    m_chain = nullptr;
    if (m_mode == "default")
        m_modeExit.clear();
}

void Keys::setModeExitKey(const std::string &spec) {
    m_modeExit.clear();
    KeysParseResult r = parseKeys(spec + " :nop");
    if (!r.bindings.empty())
        m_modeExit = r.bindings[0].chain;
}

// What the special keys do when the keys file does not bind them (keys
// file syntax). The keyboard reports them as XKB keysyms, whatever it is.
const char *Keys::specialKeyDefaults() {
    return "XF86AudioRaiseVolume :SetVolume +5%\n"
           "XF86AudioLowerVolume :SetVolume -5%\n"
           "XF86AudioMute :ToggleMute\n"
           "XF86AudioMicMute :ToggleMicMute\n"
           "XF86AudioPlay :MediaPlayPause\n"
           "XF86AudioPause :MediaPlayPause\n"
           "XF86AudioNext :MediaNext\n"
           "XF86AudioPrev :MediaPrevious\n"
           "XF86AudioStop :MediaStop\n"
           "XF86MonBrightnessUp :SetBrightness +10%\n"
           "XF86MonBrightnessDown :SetBrightness -10%\n"
           "XF86WWW :OpenDefault browser\n"
           "XF86HomePage :OpenDefault browser\n"
           "XF86Mail :OpenDefault mail\n"
           "XF86Explorer :OpenDefault files\n"
           "XF86MyComputer :OpenDefault files\n"
           // the file manager's shortcut in GNOME, KDE and Windows (keyboards
           // with a file manager key send it)
           "Mod4 e :OpenDefault files\n"
           "XF86Calculator :OpenDefault calculator\n"
           "Print :Screenshot\n"
           "XF86ScreenSaver :LockScreen\n";
}

bool Keys::handleKey(uint32_t keysym, uint32_t keycode, unsigned mods, CmdContext &ctx, Command **ran) {
    if (ran)
        *ran = nullptr;
    // exit key of a non default key mode
    if (!m_modeExit.empty() && keyMatches(m_modeExit[0], keysym, keycode, mods)) {
        setMode("default");
        return true;
    }
    Node *root = &m_modes[m_mode];
    Node *level = m_chain ? m_chain : root;
    for (auto &c : level->children) {
        if (!keyMatches(c->step, keysym, keycode, mods))
            continue;
        if (!c->children.empty()) {
            // part of a key chain: wait for the next key
            m_chain = c.get();
            if (c->cmd) {
                // a binding that is also a chain prefix fires immediately
                c->cmd->execute(m_server, ctx);
            }
            return true;
        }
        m_chain = nullptr;
        if (c->cmd) {
            c->cmd->execute(m_server, ctx);
            if (ran)
                *ran = c->cmd.get();
        }
        return true;
    }
    if (m_chain) {
        // Escape (or any non matching key) aborts the chain and is eaten
        m_chain = nullptr;
        return true;
    }
    // not bound: the built-in default of a special key
    if (m_useDefaults && m_mode == "default")
        for (auto &c : m_defaults.children)
            if (c->cmd && keyMatches(c->step, keysym, keycode, mods)) {
                c->cmd->execute(m_server, ctx);
                if (ran)
                    *ran = c->cmd.get();
                return true;
            }
    return false;
}

Keys::Node *Keys::findMouseNode(KeyStep::Type type, int button, unsigned mods, unsigned ctx_mask, bool is_double) {
    Node *root = &m_modes[m_mode];
    mods &= ~MOD_IGNORE;
    for (auto &c : root->children) {
        const KeyStep &s = c->step;
        if (s.type != type || s.button != button || s.mods != mods || s.isDouble != is_double)
            continue;
        bool ctx_ok = ctx_mask == CTX_NONE ? s.context == CTX_NONE
                                            : (s.context & ctx_mask) || s.context == CTX_NONE;
        if (!ctx_ok)
            continue;
        // bindings with an explicit context win over context-less ones
        if (s.context == CTX_NONE && ctx_mask != CTX_NONE) {
            bool better = false;
            for (auto &o : root->children)
                if (o->step.type == type && o->step.button == button && o->step.mods == mods &&
                    o->step.isDouble == is_double && (o->step.context & ctx_mask))
                    better = true;
            if (better)
                continue;
        }
        if (c->cmd)
            return c.get();
    }
    return nullptr;
}

Command *Keys::findMouse(KeyStep::Type type, int button, unsigned mods, unsigned ctx_mask, bool is_double) {
    Node *n = findMouseNode(type, button, mods, ctx_mask, is_double);
    return n ? n->cmd.get() : nullptr;
}

std::string Keys::findMouseText(KeyStep::Type type, int button, unsigned mods, unsigned ctx_mask, bool is_double) {
    Node *n = findMouseNode(type, button, mods, ctx_mask, is_double);
    return n ? n->text : std::string();
}

} // namespace fbwl
