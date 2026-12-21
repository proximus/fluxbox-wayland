// LineEdit.hh - a one line text input: editing, history and completion,
// for the text dialogs (run dialog, CommandDialog, SetTitleDialog, ...).
// Pure logic on a UTF-8 string, unit tested; drawing and keys elsewhere.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <functional>
#include <string>
#include <vector>

namespace fbwl {

class LineEdit {
public:
    explicit LineEdit(std::string text = {});

    const std::string &text() const { return m_text; }
    size_t cursor() const { return m_cursor; } // byte offset, on a character boundary
    void setText(const std::string &t);        // cursor at the end

    void insert(const std::string &utf8);      // at the cursor
    void backspace();                          // the character before the cursor
    void del();                                // the character at the cursor
    void left();
    void right();
    void home();
    void end();
    void wordLeft();                           // Ctrl+Left: to the start of the word
    void wordRight();
    void killToEnd();                          // Ctrl+K
    void killToStart();                        // Ctrl+U
    void killWord();                           // Ctrl+W: the word before the cursor

    // History, oldest first. up() shows the one before the shown one (the
    // first time: the newest), down() the next, and after the newest the
    // text being typed again. Editing leaves the history.
    void setHistory(std::vector<std::string> h);
    void up();
    void down();

    // Tab: the word before the cursor is completed from what `candidates`
    // gives for it (the word, and whether it is the first word): one
    // candidate is put in (with a space after it unless it ends in '/'),
    // several are completed to their common prefix and, on the next Tab,
    // gone through one by one. Any other edit ends a completion.
    using Completer = std::function<std::vector<std::string>(const std::string &word, bool first)>;
    void complete(const Completer &candidates);

private:
    void edited(); // leaves history browsing and completion
    std::string m_text;
    size_t m_cursor = 0;
    std::vector<std::string> m_history;
    int m_histPos = -1;     // -1: not browsing
    std::string m_typed;    // the text before browsing the history
    // completion in progress
    std::vector<std::string> m_matches;
    size_t m_match = 0;
    size_t m_wordStart = 0; // where the completed word starts
};

// Candidates for the run dialog: the first word from the programs in
// `path` (a PATH-like list), others (and a first word with a '/') from the
// files there; directories with a '/' after them, ~/ expanded for the
// lookup. Sorted, unique, at most `limit`.
std::vector<std::string> runCompletions(const std::string &word, bool first, const std::string &path,
                                        size_t limit = 200);

} // namespace fbwl
