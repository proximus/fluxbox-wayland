// ToolbarSettings.cc - the clock format and iconbar.mode as the toolbar
// menu changes them.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "ToolbarSettings.hh"
#include "CommandParser.hh"
#include "StringUtil.hh"

#include <vector>

namespace fbwl {

namespace {

// glibc's strftime: % [flags _-0^#] [width] [E or O] conversion. The
// position of the conversion character after the % at `i`.
size_t conversionAt(const std::string &fmt, size_t i) {
    size_t j = i + 1;
    while (j < fmt.size() && std::string("_-0^#").find(fmt[j]) != std::string::npos)
        ++j;
    while (j < fmt.size() && fmt[j] >= '0' && fmt[j] <= '9')
        ++j;
    if (j < fmt.size() && (fmt[j] == 'E' || fmt[j] == 'O'))
        ++j;
    return j;
}

// every conversion %X -> %Y, its flags and width kept (%02k -> %02l; not
// %%X, a literal %)
std::string replaceCodes(const std::string &fmt, const std::vector<std::pair<char, char>> &codes) {
    std::string out;
    for (size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] != '%') {
            out += fmt[i];
            continue;
        }
        size_t j = conversionAt(fmt, i);
        if (j >= fmt.size()) {
            out += fmt.substr(i);
            break;
        }
        char c = fmt[j];
        for (const auto &[from, to] : codes)
            if (c == from) {
                c = to;
                break;
            }
        out += fmt.substr(i, j - i);
        out += c;
        i = j;
    }
    return out;
}

bool hasCode(const std::string &fmt, const std::string &codes) {
    for (size_t i = 0; i < fmt.size(); ++i)
        if (fmt[i] == '%') {
            size_t j = conversionAt(fmt, i);
            if (j < fmt.size() && codes.find(fmt[j]) != std::string::npos)
                return true;
            i = j; // past %% and the others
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
    // %p / %P (with flags) and a space before them
    std::string res;
    for (size_t i = 0; i < out.size(); ++i) {
        if (out[i] == '%') {
            size_t j = conversionAt(out, i);
            if (j < out.size() && (out[j] == 'p' || out[j] == 'P')) {
                if (!res.empty() && res.back() == ' ')
                    res.pop_back();
                i = j;
                continue;
            }
            res += out.substr(i, j - i + 1);
            i = j;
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

const std::vector<std::string> &toolbarToolOrder() {
    static const std::vector<std::string> order = {"prevworkspace", "workspacename", "nextworkspace", "iconbar",
                                                   "systemtray", "prevwindow", "nextwindow", "keyboardlayout",
                                                   "volume", "fps", "clock"};
    return order;
}

namespace {

std::vector<std::string> toolList(const std::string &tools) {
    std::vector<std::string> out;
    for (const std::string &t : split(tools, ','))
        if (!trim(t).empty())
            out.push_back(trim(t));
    return out;
}

} // namespace

bool toolsHas(const std::string &tools, const std::string &tool) {
    for (const std::string &t : toolList(tools))
        if (iequals(t, tool))
            return true;
    return false;
}

std::string toolsWith(const std::string &tools, const std::string &tool, bool on) {
    std::vector<std::string> list = toolList(tools);
    std::vector<std::string> out;
    for (const std::string &t : list)
        if (!iequals(t, tool))
            out.push_back(t);
    if (on) {
        // after the last tool that comes before it in the default order
        const auto &order = toolbarToolOrder();
        auto rank = [&](const std::string &t) {
            for (size_t i = 0; i < order.size(); ++i)
                if (iequals(order[i], t))
                    return static_cast<int>(i);
            return -1;
        };
        int mine = rank(tool);
        size_t at = 0;
        for (size_t i = 0; i < out.size(); ++i)
            if (rank(out[i]) >= 0 && rank(out[i]) < mine)
                at = i + 1;
        out.insert(out.begin() + static_cast<long>(at), toLower(tool));
    }
    std::string s;
    for (const std::string &t : out)
        s += (s.empty() ? "" : ", ") + t;
    return s;
}

std::string formatNumber(const std::string &fmt, int fps) {
    std::string out;
    for (size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] == '%' && i + 1 < fmt.size() && fmt[i + 1] == 'd') {
            out += std::to_string(fps);
            ++i;
        } else if (fmt[i] == '%' && i + 1 < fmt.size() && fmt[i + 1] == '%') {
            out += '%';
            ++i;
        } else {
            out += fmt[i];
        }
    }
    return out;
}

} // namespace fbwl
