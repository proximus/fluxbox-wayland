// Keys.cc - key and mouse bindings at runtime.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Keys.hh"
#include "Server.hh"
#include "StringUtil.hh"

#include <xkbcommon/xkbcommon-keysyms.h>

namespace fbwl {

const char *Keys::defaultKeys() {
    // fluxbox' stock keys file (data/keys), with two changes for wayland:
    // Mod1 F1 starts foot unless $FLUXBOX_TERMINAL is set (Mod1 F2's fbrun
    // is the built-in run dialog, or $FLUXBOX_RUN), and dragging a border or the handle resizes
    // the window ("StartResizing NearestCornerOrEdge": from the corner near
    // a corner, otherwise from the nearest edge) instead of moving it.
    return R"(
OnDesktop Mouse1 :HideMenus
OnDesktop Mouse2 :WorkspaceMenu
OnDesktop Mouse3 :RootMenu
OnDesktop Mouse4 :PrevWorkspace
OnDesktop Mouse5 :NextWorkspace
OnToolbar Mouse4 :PrevWindow {static groups} (iconhidden=no)
OnToolbar Mouse5 :NextWindow {static groups} (iconhidden=no)
OnWindow Mod1 Mouse1 :MacroCmd {Raise} {Focus} {StartMoving}
OnWindowBorder Move1 :StartResizing NearestCornerOrEdge
OnWindow Mod1 Mouse3 :MacroCmd {Raise} {Focus} {StartResizing NearestCorner}
OnLeftGrip Move1 :StartResizing bottomleft
OnRightGrip Move1 :StartResizing bottomright
OnWindow Mod1 Mouse2 :Lower
OnTitlebar Control Mouse1 :StartTabbing
OnTitlebar Double Mouse1 :Shade
OnTitlebar Mouse1 :MacroCmd {Raise} {Focus} {ActivateTab}
OnTitlebar Move1  :StartMoving
OnTitlebar Mouse2 :Lower
OnTitlebar Mouse3 :WindowMenu
Mod1 Tab :NextWindow {groups} (workspace=[current])
Mod1 Shift Tab :PrevWindow {groups} (workspace=[current])
Mod4 Tab :NextTab
Mod4 Shift Tab :PrevTab
Mod4 1 :Tab 1
Mod4 2 :Tab 2
Mod4 3 :Tab 3
Mod4 4 :Tab 4
Mod4 5 :Tab 5
Mod4 6 :Tab 6
Mod4 7 :Tab 7
Mod4 8 :Tab 8
Mod4 9 :Tab 9
Mod1 F1 :Exec ${FLUXBOX_TERMINAL:-foot}
Mod1 F2 :Exec ${FLUXBOX_RUN:-fbrun}
176 :Exec amixer sset Master,0 1+
174 :Exec amixer sset Master,0 1-
160 :Exec amixer sset Master,0 toggle
Mod1 F4 :Close
Mod1 F5 :Kill
Mod1 F9 :Minimize
Mod1 F10 :Maximize
Mod1 F11 :Fullscreen
Mod1 space :WindowMenu
Control Mod1 Delete :Exit
Control Mod1 Left :PrevWorkspace
Control Mod1 Right :NextWorkspace
Mod4 Left :SendToPrevWorkspace
Mod4 Right :SendToNextWorkspace
Control Mod4 Left :TakeToPrevWorkspace
Control Mod4 Right :TakeToNextWorkspace
Control F1 :Workspace 1
Control F2 :Workspace 2
Control F3 :Workspace 3
Control F4 :Workspace 4
Control F5 :Workspace 5
Control F6 :Workspace 6
Control F7 :Workspace 7
Control F8 :Workspace 8
Control F9 :Workspace 9
Control F10 :Workspace 10
Control F11 :Workspace 11
Control F12 :Workspace 12
Mod4 F1 :SendToWorkspace 1
Mod4 F2 :SendToWorkspace 2
Mod4 F3 :SendToWorkspace 3
Mod4 F4 :SendToWorkspace 4
Mod4 F5 :SendToWorkspace 5
Mod4 F6 :SendToWorkspace 6
Mod4 F7 :SendToWorkspace 7
Mod4 F8 :SendToWorkspace 8
Mod4 F9 :SendToWorkspace 9
Mod4 F10 :SendToWorkspace 10
Mod4 F11 :SendToWorkspace 11
Mod4 F12 :SendToWorkspace 12
Control Mod4 F1 :TakeToWorkspace 1
Control Mod4 F2 :TakeToWorkspace 2
Control Mod4 F3 :TakeToWorkspace 3
Control Mod4 F4 :TakeToWorkspace 4
Control Mod4 F5 :TakeToWorkspace 5
Control Mod4 F6 :TakeToWorkspace 6
Control Mod4 F7 :TakeToWorkspace 7
Control Mod4 F8 :TakeToWorkspace 8
Control Mod4 F9 :TakeToWorkspace 9
Control Mod4 F10 :TakeToWorkspace 10
Control Mod4 F11 :TakeToWorkspace 11
Control Mod4 F12 :TakeToWorkspace 12
)";
}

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
    return ok;
}

void Keys::add(const KeyBinding &kb) {
    auto cmd = buildCommand(m_server, kb.command);
    if (!cmd) {
        errors.push_back("line " + std::to_string(kb.line) + ": bad command '" + kb.command + "'");
        wlr_log(WLR_ERROR, "keys: line %d: bad command '%s'", kb.line, kb.command.c_str());
        return;
    }
    Node *node = &m_modes[kb.mode];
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

bool Keys::handleKey(uint32_t keysym, uint32_t keycode, unsigned mods, CmdContext &ctx) {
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
        if (c->cmd)
            c->cmd->execute(m_server, ctx);
        return true;
    }
    if (m_chain) {
        // Escape (or any non matching key) aborts the chain and is eaten
        m_chain = nullptr;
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
