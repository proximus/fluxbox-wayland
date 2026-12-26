// ToolbarSettings.cc - the clock format and iconbar.mode as the toolbar
// menu changes them.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "ToolbarSettings.hh"
#include "CommandParser.hh"
#include "StringUtil.hh"

#include <vector>

namespace fbwl {

namespace {

// every conversion %X -> %Y (not %%X, a literal %)
std::string replaceCodes(const std::string &fmt, const std::vector<std::pair<char, char>> &codes) {
    std::string out;
    for (size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] != '%' || i + 1 >= fmt.size()) {
            out += fmt[i];
            continue;
        }
        char c = fmt[++i];
        for (const auto &[from, to] : codes)
            if (c == from) {
                c = to;
                break;
            }
        out += '%';
        out += c;
    }
    return out;
}

bool hasCode(const std::string &fmt, const std::string &codes) {
    for (size_t i = 0; i + 1 < fmt.size(); ++i)
        if (fmt[i] == '%') {
            if (codes.find(fmt[i + 1]) != std::string::npos)
                return true;
            ++i; // %% and the others
        }
    return false;
}

// the words in the braces of a mode, in order
std::vector<std::string> optionWords(const std::string &mode, std::string &rest) {
    std::vector<std::string> words;
    for (const std::string &g : braceGroups(mode, &rest))
        for (const std::string &w : splitWs(g))
            words.push_back(w);
    return words;
}

std::string joinMode(const std::vector<std::string> &words, const std::string &pattern) {
    std::string opts;
    for (const std::string &w : words)
        opts += (opts.empty() ? "" : " ") + w;
    std::string p = trim(pattern);
    if (opts.empty())
        return p;
    return "{" + opts + "}" + (p.empty() ? "" : " " + p);
}

} // namespace

bool clockIs12h(const std::string &fmt) { return hasCode(fmt, "Ilr"); }

std::string clock12h(const std::string &fmt) {
    std::string out = replaceCodes(fmt, {{'H', 'I'}, {'k', 'l'}, {'T', 'r'}});
    if (!hasCode(out, "pPr"))
        out += " %p";
    return out;
}

std::string clock24h(const std::string &fmt) {
    std::string out = replaceCodes(fmt, {{'I', 'H'}, {'l', 'k'}, {'r', 'T'}});
    // %p / %P and a space before them
    std::string res;
    for (size_t i = 0; i < out.size(); ++i) {
        if (out[i] == '%' && i + 1 < out.size()) {
            if (out[i + 1] == 'p' || out[i + 1] == 'P') {
                if (!res.empty() && res.back() == ' ')
                    res.pop_back();
                ++i;
                continue;
            }
            res += out[i];
            res += out[++i];
            continue;
        }
        res += out[i];
    }
    return trim(res);
}

std::string iconbarPattern(const std::string &mode) {
    std::string rest;
    optionWords(mode, rest);
    std::string out;
    for (const std::string &w : splitWs(toLower(rest)))
        out += (out.empty() ? "" : " ") + w;
    return out;
}

bool iconbarOption(const std::string &mode, const std::string &option) {
    std::string rest;
    for (const std::string &w : optionWords(mode, rest))
        if (iequals(w, option))
            return true;
    return false;
}

std::string iconbarWithPattern(const std::string &mode, const std::string &pattern) {
    std::string rest;
    return joinMode(optionWords(mode, rest), pattern);
}

std::string iconbarWithOption(const std::string &mode, const std::string &option, bool on) {
    std::string rest;
    std::vector<std::string> words, all = optionWords(mode, rest);
    for (const std::string &w : all)
        if (!iequals(w, option))
            words.push_back(w);
    if (on) {
        // fluxbox writes "static groups": static first
        if (iequals(option, "static"))
            words.insert(words.begin(), toLower(option));
        else
            words.push_back(toLower(option));
    }
    return joinMode(words, rest);
}

} // namespace fbwl
