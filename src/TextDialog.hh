// TextDialog.hh - fluxbox' text input dialogs: the run dialog (fbrun),
// CommandDialog, SetTitleDialog, SetWorkspaceNameDialog and
// SetResourceValueDialog. One line of text in a small box drawn in the menu
// style, centred on the monitor with the pointer; it has the keyboard while
// it is open. Enter accepts, Escape (or a click outside) cancels.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include "LineEdit.hh"
#include "SceneImage.hh"
#include "Server.hh"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace fbwl {

class TextDialog {
public:
    struct Options {
        std::string title;                       // "Run", "Command", "Set Title", ...
        std::string text;                        // what it starts with
        std::function<void(const std::string &)> accept;
        LineEdit::Completer completer;           // Tab (none: Tab does nothing)
        std::string historyFile;                 // read at open, the accepted line added at the end
        size_t historySize = 100;
    };
    TextDialog(Server &s, Options o);
    ~TextDialog();
    TextDialog(const TextDialog &) = delete;
    TextDialog &operator=(const TextDialog &) = delete;

    // a key press with its keysym (after the modifiers) and the text it
    // types; a release (keycode) ends a key repeat
    void keyPressed(uint32_t keycode, uint32_t sym, unsigned mods, const std::string &utf8);
    void keyReleased(uint32_t keycode);
    bool contains(double lx, double ly) const;
    void stop(); // hidden and quiet, before it is deleted
    const std::string &title() const { return m_opt.title; }
    const LineEdit &edit() const { return m_edit; }

    NodeTag tag;

private:
    void render();
    void place();
    void handle(uint32_t sym, unsigned mods, const std::string &utf8);
    void finish(bool accepted); // closes (deletes) the dialog via the server
    void saveHistory(const std::string &line);

    Server &m_server;
    Options m_opt;
    LineEdit m_edit;
    wlr_scene_tree *m_tree = nullptr;
    std::unique_ptr<SceneImage> m_image;
    int m_x = 0, m_y = 0, m_w = 0, m_h = 0;
    // key repeat (keys the dialog gets are not repeated by clients)
    wl_event_source *m_repeat = nullptr;
    uint32_t m_repeatKey = 0, m_repeatSym = 0;
    unsigned m_repeatMods = 0;
    std::string m_repeatText;
};

// the dialogs (Server::dialog holds the open one; a new one replaces it)
void showDialog(Server &s, TextDialog::Options o);
void openRunDialog(Server &s);              // fbrun: a command line, history in ~/.fluxbox/fbrun_history
void openCommandDialog(Server &s);          // CommandDialog: a fluxbox command
void openSetTitleDialog(Server &s, Window *w);
void openWorkspaceNameDialog(Server &s);    // the current workspace's name
void openResourceDialog(Server &s);         // SetResourceValueDialog: "name value"

} // namespace fbwl
