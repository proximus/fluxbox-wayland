// Keys.hh - key and mouse bindings at runtime (built from the keys file).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "Commands.hh"
#include "KeysParser.hh"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace fbwl {

class Server;

class Keys {
public:
    explicit Keys(Server &s) : m_server(s) {}
    // Loads the keys file; falls back to built in defaults when missing.
    bool load(const std::string &path);
    const std::string &path() const { return m_path; }
    std::vector<std::string> errors;

    // Returns true when the key event was consumed by a binding (or chain);
    // `ran` the command it ran (for the repeat of a held key), else nullptr.
    // Keys the keys file does not bind get the built-in defaults
    // (specialKeyDefaults: the volume and other special keys) unless
    // session.keyDefaults is false.
    bool handleKey(uint32_t keysym, uint32_t xkeycode, unsigned mods, CmdContext &ctx, Command **ran = nullptr);
    static const char *specialKeyDefaults();

    // Finds a mouse binding. `ctx_mask` is the single context to look for
    // (callers try from the most to the least specific one).
    Command *findMouse(KeyStep::Type type, int button, unsigned mods, unsigned ctx_mask, bool is_double);
    // The command text of the same binding ("" if none), e.g. to show the
    // right cursor before a drag starts.
    std::string findMouseText(KeyStep::Type type, int button, unsigned mods, unsigned ctx_mask, bool is_double);

    void setMode(const std::string &mode);
    void setModeExitKey(const std::string &spec);
    const std::string &mode() const { return m_mode; }
    void resetChain() { m_chain = nullptr; }
    bool inChain() const { return m_chain != nullptr; }

    static std::string defaultKeys();

private:
    struct Node {
        KeyStep step;
        std::unique_ptr<Command> cmd;
        std::string text;
        std::vector<std::unique_ptr<Node>> children;
    };
    void add(const KeyBinding &kb, Node *into = nullptr); // into: else its mode's tree
    Node *findMouseNode(KeyStep::Type type, int button, unsigned mods, unsigned ctx_mask, bool is_double);
    static bool keyMatches(const KeyStep &s, uint32_t keysym, uint32_t keycode, unsigned mods);

    Server &m_server;
    std::string m_path;
    std::map<std::string, Node> m_modes;
    Node m_defaults;          // specialKeyDefaults(), single keys
    bool m_useDefaults = true; // session.keyDefaults
    std::string m_mode = "default";
    Node *m_chain = nullptr;
    std::vector<KeyStep> m_modeExit;
};

} // namespace fbwl
