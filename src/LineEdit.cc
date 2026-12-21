// LineEdit.cc - a one line text input.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "LineEdit.hh"
#include "StringUtil.hh"

#include <algorithm>
#include <cstdlib>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

namespace fbwl {

namespace {
bool isCont(unsigned char c) { return (c & 0xc0) == 0x80; }
bool isSpace(char c) { return c == ' ' || c == '\t'; }
} // namespace

LineEdit::LineEdit(std::string text) { setText(std::move(text)); }

void LineEdit::setText(const std::string &t) {
    edited(); // a new text: no completion or history browsing going on
    m_text = t;
    m_cursor = m_text.size();
}

void LineEdit::edited() {
    m_histPos = -1;
    m_matches.clear();
}

void LineEdit::insert(const std::string &utf8) {
    if (utf8.empty())
        return;
    // no control characters (a newline would end up in a title)
    std::string s;
    for (char c : utf8)
        if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7f)
            s += c;
    if (s.empty())
        return;
    edited();
    m_text.insert(m_cursor, s);
    m_cursor += s.size();
}

void LineEdit::backspace() {
    if (m_cursor == 0)
        return;
    edited();
    size_t p = m_cursor - 1;
    while (p > 0 && isCont(static_cast<unsigned char>(m_text[p])))
        --p;
    m_text.erase(p, m_cursor - p);
    m_cursor = p;
}

void LineEdit::del() {
    if (m_cursor >= m_text.size())
        return;
    edited();
    size_t e = m_cursor + 1;
    while (e < m_text.size() && isCont(static_cast<unsigned char>(m_text[e])))
        ++e;
    m_text.erase(m_cursor, e - m_cursor);
}

void LineEdit::left() {
    m_matches.clear();
    if (m_cursor == 0)
        return;
    --m_cursor;
    while (m_cursor > 0 && isCont(static_cast<unsigned char>(m_text[m_cursor])))
        --m_cursor;
}

void LineEdit::right() {
    m_matches.clear();
    if (m_cursor >= m_text.size())
        return;
    ++m_cursor;
    while (m_cursor < m_text.size() && isCont(static_cast<unsigned char>(m_text[m_cursor])))
        ++m_cursor;
}

void LineEdit::home() {
    m_matches.clear();
    m_cursor = 0;
}

void LineEdit::end() {
    m_matches.clear();
    m_cursor = m_text.size();
}

void LineEdit::wordLeft() {
    m_matches.clear();
    while (m_cursor > 0 && isSpace(m_text[m_cursor - 1]))
        --m_cursor;
    while (m_cursor > 0 && !isSpace(m_text[m_cursor - 1]))
        --m_cursor;
}

void LineEdit::wordRight() {
    m_matches.clear();
    while (m_cursor < m_text.size() && isSpace(m_text[m_cursor]))
        ++m_cursor;
    while (m_cursor < m_text.size() && !isSpace(m_text[m_cursor]))
        ++m_cursor;
}

void LineEdit::killToEnd() {
    edited();
    m_text.erase(m_cursor);
}

void LineEdit::killToStart() {
    edited();
    m_text.erase(0, m_cursor);
    m_cursor = 0;
}

void LineEdit::killWord() {
    if (m_cursor == 0)
        return;
    edited();
    size_t p = m_cursor;
    while (p > 0 && isSpace(m_text[p - 1]))
        --p;
    while (p > 0 && !isSpace(m_text[p - 1]))
        --p;
    m_text.erase(p, m_cursor - p);
    m_cursor = p;
}

void LineEdit::setHistory(std::vector<std::string> h) {
    m_history = std::move(h);
    m_histPos = -1;
}

void LineEdit::up() {
    if (m_history.empty())
        return;
    m_matches.clear();
    if (m_histPos < 0) {
        m_typed = m_text;
        m_histPos = static_cast<int>(m_history.size());
    }
    if (m_histPos > 0)
        --m_histPos;
    std::string t = m_history[m_histPos];
    int keep = m_histPos;
    setText(t);
    m_histPos = keep;
}

void LineEdit::down() {
    if (m_histPos < 0)
        return;
    m_matches.clear();
    if (m_histPos + 1 < static_cast<int>(m_history.size())) {
        int keep = m_histPos + 1;
        setText(m_history[keep]);
        m_histPos = keep;
    } else {
        setText(m_typed); // back to what was being typed
        m_histPos = -1;
    }
}

void LineEdit::complete(const Completer &candidates) {
    if (!m_matches.empty()) {
        // the next of several matches
        m_match = (m_match + 1) % m_matches.size();
        m_text.replace(m_wordStart, m_cursor - m_wordStart, m_matches[m_match]);
        m_cursor = m_wordStart + m_matches[m_match].size();
        return;
    }
    size_t start = m_cursor;
    while (start > 0 && !isSpace(m_text[start - 1]))
        --start;
    std::string word = m_text.substr(start, m_cursor - start);
    bool first = m_text.find_first_not_of(" \t") >= start;
    std::vector<std::string> c = candidates ? candidates(word, first) : std::vector<std::string>{};
    if (c.empty())
        return;
    m_histPos = -1;
    if (c.size() == 1) {
        std::string w = c[0];
        if (w.back() != '/')
            w += ' ';
        m_text.replace(start, m_cursor - start, w);
        m_cursor = start + w.size();
        return;
    }
    // the common prefix first; the next Tab goes through them
    std::string prefix = c[0];
    for (const auto &s : c) {
        size_t n = 0;
        while (n < prefix.size() && n < s.size() && prefix[n] == s[n])
            ++n;
        prefix.resize(n);
    }
    while (!prefix.empty() && isCont(static_cast<unsigned char>(prefix.back())))
        prefix.pop_back();
    if (prefix.size() > word.size()) {
        m_text.replace(start, m_cursor - start, prefix);
        m_cursor = start + prefix.size();
        return;
    }
    m_matches = c;
    m_wordStart = start;
    m_match = 0;
    m_text.replace(start, m_cursor - start, m_matches[0]);
    m_cursor = start + m_matches[0].size();
}

std::vector<std::string> runCompletions(const std::string &word, bool first, const std::string &path, size_t limit) {
    std::vector<std::string> out;
    auto add = [&](const std::string &s) {
        if (out.size() < limit)
            out.push_back(s);
    };
    if (first && word.find('/') == std::string::npos) {
        // programs in the PATH
        for (const auto &dir : split(path, ':')) {
            if (dir.empty())
                continue;
            DIR *d = opendir(dir.c_str());
            if (!d)
                continue;
            while (dirent *e = readdir(d)) {
                std::string n = e->d_name;
                if (n.empty() || n[0] == '.' || n.compare(0, word.size(), word) != 0)
                    continue;
                std::string p = dir + "/" + n;
                struct stat st;
                if (stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode) && access(p.c_str(), X_OK) == 0)
                    add(n);
            }
            closedir(d);
        }
    } else {
        // files: the directory part as typed, ~ expanded for the lookup
        size_t slash = word.rfind('/');
        std::string dirTyped = slash == std::string::npos ? "" : word.substr(0, slash + 1);
        std::string base = slash == std::string::npos ? word : word.substr(slash + 1);
        std::string dir = dirTyped.empty() ? "." : expandPath(dirTyped);
        if (DIR *d = opendir(dir.c_str())) {
            while (dirent *e = readdir(d)) {
                std::string n = e->d_name;
                if (n == "." || n == ".." || (n[0] == '.' && (base.empty() || base[0] != '.')))
                    continue;
                if (n.compare(0, base.size(), base) != 0)
                    continue;
                std::string full = (dir == "." && dirTyped.empty() ? n : dir + "/" + n);
                bool isDir = isDirectory(full);
                add(dirTyped + n + (isDir ? "/" : ""));
            }
            closedir(d);
        }
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

} // namespace fbwl
