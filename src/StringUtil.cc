// StringUtil.cc - small string helpers shared by the parsers.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "StringUtil.hh"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <dirent.h>
#include <sys/stat.h>
#include <pwd.h>
#include <unistd.h>

namespace fbwl {

std::string toLower(std::string_view s) {
    std::string r(s);
    for (auto &c : r)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}

std::string trim(std::string_view s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b])))
        ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1])))
        --e;
    return std::string(s.substr(b, e - b));
}

bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}

bool startsWithI(std::string_view s, std::string_view prefix) {
    return s.size() >= prefix.size() && iequals(s.substr(0, prefix.size()), prefix);
}

std::vector<std::string> split(std::string_view s, char sep, bool skip_empty) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= s.size()) {
        size_t end = s.find(sep, start);
        if (end == std::string_view::npos)
            end = s.size();
        std::string part = trim(s.substr(start, end - start));
        if (!part.empty() || !skip_empty)
            out.push_back(std::move(part));
        start = end + 1;
    }
    return out;
}

std::vector<std::string> splitWs(std::string_view s) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i])))
            ++i;
        size_t b = i;
        while (i < s.size() && !std::isspace(static_cast<unsigned char>(s[i])))
            ++i;
        if (i > b)
            out.emplace_back(s.substr(b, i - b));
    }
    return out;
}

std::string homeDir() {
    if (const char *h = getenv("HOME"); h && *h)
        return h;
    if (passwd *pw = getpwuid(getuid()))
        return pw->pw_dir;
    return "/";
}

std::string homeRelative(std::string_view path, const std::string &home) {
    std::string p(path);
    if (home.empty() || home == "/")
        return p;
    std::string h = home.back() == '/' ? home.substr(0, home.size() - 1) : home;
    if (p == h)
        return "~";
    if (p.size() > h.size() && p.compare(0, h.size(), h) == 0 && p[h.size()] == '/')
        return "~" + p.substr(h.size());
    return p;
}

std::string expandPath(std::string_view path) {
    std::string in = trim(path);
    std::string out;
    size_t i = 0;
    if (!in.empty() && in[0] == '~' && (in.size() == 1 || in[1] == '/')) {
        out = homeDir();
        i = 1;
    }
    while (i < in.size()) {
        char c = in[i];
        if (c == '$' && i + 1 < in.size()) {
            size_t b = i + 1, e;
            std::string name;
            if (in[b] == '{') {
                e = in.find('}', b);
                if (e == std::string::npos) {
                    out += in.substr(i);
                    break;
                }
                name = in.substr(b + 1, e - b - 1);
                i = e + 1;
            } else {
                e = b;
                while (e < in.size() && (std::isalnum(static_cast<unsigned char>(in[e])) || in[e] == '_'))
                    ++e;
                if (e == b) {
                    out += c;
                    ++i;
                    continue;
                }
                name = in.substr(b, e - b);
                i = e;
            }
            if (const char *v = getenv(name.c_str()))
                out += v;
            continue;
        }
        out += c;
        ++i;
    }
    return out;
}

void skipWs(std::string_view s, size_t &pos) {
    while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos])))
        ++pos;
}

std::optional<std::string> takeDelimitedFlat(std::string_view s, size_t &pos,
                                             char open, char close) {
    if (pos >= s.size() || s[pos] != open)
        return std::nullopt;
    std::string out;
    for (size_t i = pos + 1; i < s.size(); ++i) {
        char c = s[i];
        if (c == '\\' && i + 1 < s.size() && s[i + 1] == close) {
            out += close;
            ++i;
            continue;
        }
        if (c == close) {
            pos = i + 1;
            return out;
        }
        out += c;
    }
    return std::nullopt;
}

std::optional<std::string> takeDelimited(std::string_view s, size_t &pos,
                                         char open, char close) {
    if (pos >= s.size() || s[pos] != open)
        return std::nullopt;
    int depth = 0;
    std::string out;
    for (size_t i = pos; i < s.size(); ++i) {
        char c = s[i];
        if (c == '\\' && i + 1 < s.size()) {
            // keep escapes of anything but our delimiters verbatim
            char n = s[i + 1];
            if (n == open || n == close || n == '\\') {
                if (depth > 0)
                    out += n;
                ++i;
                continue;
            }
        }
        if (c == open && (open != close || depth == 0)) {
            if (depth > 0)
                out += c;
            ++depth;
            continue;
        }
        if (c == close) {
            --depth;
            if (depth == 0) {
                pos = i + 1;
                return out;
            }
            out += c;
            continue;
        }
        out += c;
    }
    return std::nullopt;
}

std::optional<int> toInt(std::string_view s) {
    std::string t = trim(s);
    if (t.empty())
        return std::nullopt;
    char *end = nullptr;
    long v = std::strtol(t.c_str(), &end, 10);
    if (end == t.c_str() || *end != '\0')
        return std::nullopt;
    return static_cast<int>(v);
}

std::optional<double> toDouble(std::string_view s) {
    std::string t = trim(s);
    if (t.empty())
        return std::nullopt;
    char *end = nullptr;
    double v = std::strtod(t.c_str(), &end);
    if (end == t.c_str() || *end != '\0')
        return std::nullopt;
    return v;
}

bool toBool(std::string_view s, bool def) {
    std::string t = toLower(trim(s));
    if (t == "true" || t == "yes" || t == "on" || t == "1")
        return true;
    if (t == "false" || t == "no" || t == "off" || t == "0")
        return false;
    return def;
}

std::string readFile(const std::string &path, bool *ok) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        if (ok)
            *ok = false;
        return {};
    }
    std::stringstream ss;
    ss << f.rdbuf();
    if (ok)
        *ok = true;
    return ss.str();
}

bool fileExists(const std::string &path) {
    struct stat st;
    return ::stat(path.c_str(), &st) == 0;
}

std::string fileStamp(const std::string &path) {
    struct stat st;
    if (::stat(path.c_str(), &st) != 0)
        return "-";
    return std::to_string(st.st_mtim.tv_sec) + "." + std::to_string(st.st_mtim.tv_nsec) + "/" +
           std::to_string(st.st_size);
}

bool isDirectory(const std::string &path) {
    struct stat st;
    return ::stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

std::vector<std::string> listDirectory(const std::string &path) {
    std::vector<std::string> out;
    DIR *d = opendir(path.c_str());
    if (!d)
        return out;
    while (dirent *e = readdir(d)) {
        if (e->d_name[0] == '.')
            continue;
        out.emplace_back(e->d_name);
    }
    closedir(d);
    std::sort(out.begin(), out.end());
    return out;
}

std::string dirName(const std::string &path) {
    size_t p = path.find_last_of('/');
    if (p == std::string::npos)
        return ".";
    if (p == 0)
        return "/";
    return path.substr(0, p);
}

std::string baseName(const std::string &path) {
    size_t p = path.find_last_of('/');
    return p == std::string::npos ? path : path.substr(p + 1);
}

} // namespace fbwl
