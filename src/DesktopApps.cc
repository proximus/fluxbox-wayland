// DesktopApps.cc - the installed programs for the Applications menu.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "DesktopApps.hh"
#include "StringUtil.hh"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <cstdlib>
#include <map>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

namespace fbwl {

namespace {

// how deep the applications directories are read (Wine nests its entries:
// wine/Programs/<Publisher>/<Game>/...)
constexpr int kMaxDepth = 6;

// a value's escapes (Desktop Entry Specification, "Possible value types")
std::string unescapeValue(std::string_view v) {
    std::string out;
    out.reserve(v.size());
    for (size_t i = 0; i < v.size(); ++i) {
        if (v[i] != '\\' || i + 1 >= v.size()) {
            out += v[i];
            continue;
        }
        char c = v[++i];
        switch (c) {
        case 's': out += ' '; break;
        case 'n': out += '\n'; break;
        case 't': out += '\t'; break;
        case 'r': out += '\r'; break;
        case '\\': out += '\\'; break;
        default: out += '\\'; out += c; break; // \; in lists, Exec's own quoting
        }
    }
    return out;
}

// a list value: ';' separated, "\;" is a ';' in an item
std::vector<std::string> splitList(std::string_view v) {
    std::vector<std::string> out;
    std::string cur;
    for (size_t i = 0; i < v.size(); ++i) {
        if (v[i] == '\\' && i + 1 < v.size() && v[i + 1] == ';') {
            cur += ';';
            ++i;
        } else if (v[i] == ';') {
            if (!cur.empty())
                out.push_back(trim(cur));
            cur.clear();
        } else {
            cur += v[i];
        }
    }
    if (!trim(cur).empty())
        out.push_back(trim(cur));
    return out;
}

// for sh: 'it''s' style single quotes
std::string shQuote(const std::string &s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'')
            out += "'\\''";
        else
            out += c;
    }
    return out + "'";
}

bool anyIn(const std::vector<std::string> &list, const std::vector<std::string> &desktops) {
    for (const auto &a : list)
        for (const auto &d : desktops)
            if (iequals(a, d))
                return true;
    return false;
}

std::string categoryOf(const std::vector<std::string> &cats) {
    for (const auto &c : cats) {
        if (c == "Audio" || c == "Video")
            return "AudioVideo";
        for (const auto &[key, label] : appCategories())
            if (c == key)
                return key;
    }
    return {};
}

bool programInPath(const std::string &prog) {
    if (prog.empty())
        return false;
    if (prog.find('/') != std::string::npos)
        return access(prog.c_str(), X_OK) == 0;
    const char *path = getenv("PATH");
    for (const auto &d : split(path && *path ? path : "/usr/local/bin:/usr/bin:/bin", ':'))
        if (access((d + "/" + prog).c_str(), X_OK) == 0)
            return true;
    return false;
}

void scan(const std::string &dir, const std::string &prefix, const std::vector<std::string> &subdirs,
          const DesktopEnv &env, std::set<std::string> &seen, std::vector<DesktopApp> &out) {
    for (const auto &name : listDirectory(dir)) {
        std::string p = dir + "/" + name;
        if (isDirectory(p)) {
            if (static_cast<int>(subdirs.size()) < kMaxDepth) {
                std::vector<std::string> sub = subdirs;
                sub.push_back(name);
                scan(p, prefix + name + "-", sub, env, seen, out);
            }
            continue;
        }
        const std::string ext = ".desktop";
        if (name.size() <= ext.size() || name.compare(name.size() - ext.size(), ext.size(), ext) != 0)
            continue;
        std::string id = prefix + name.substr(0, name.size() - ext.size());
        // the first directory with this id decides, also when it hides it
        if (!seen.insert(id).second)
            continue;
        bool ok = false;
        std::string text = readFile(p, &ok);
        if (!ok)
            continue;
        DesktopApp app;
        if (!parseDesktopEntry(text, id, env, app, p))
            continue;
        // Wine's: wine/Programs/<folders>/name.desktop, no category of its own
        if (!subdirs.empty() && subdirs[0] == "wine") {
            size_t from = subdirs.size() > 1 && subdirs[1] == "Programs" ? 2 : 1;
            app.folders.assign(subdirs.begin() + static_cast<long>(from), subdirs.end());
            if (app.category.empty())
                app.category = "Wine";
        }
        out.push_back(std::move(app));
    }
}

void collectMtimes(const std::string &dir, int depth, std::string &sig) {
    struct stat st;
    if (stat(dir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) {
        sig += dir + "=-;";
        return;
    }
    sig += dir + "=" + std::to_string(st.st_mtim.tv_sec) + "." + std::to_string(st.st_mtim.tv_nsec) + ";";
    if (depth >= kMaxDepth)
        return;
    for (const auto &name : listDirectory(dir)) {
        std::string p = dir + "/" + name;
        if (isDirectory(p))
            collectMtimes(p, depth + 1, sig);
    }
}

} // namespace

std::vector<std::string> localeNames(const std::string &lang) {
    // lang_COUNTRY.ENCODING@MODIFIER; the encoding does not count
    std::string l = lang, mod;
    size_t at = l.find('@');
    if (at != std::string::npos) {
        mod = l.substr(at + 1);
        l.resize(at);
    }
    size_t dot = l.find('.');
    if (dot != std::string::npos)
        l.resize(dot);
    if (l.empty() || l == "C" || l == "POSIX")
        return {};
    std::string base = l, country;
    size_t us = l.find('_');
    if (us != std::string::npos) {
        base = l.substr(0, us);
        country = l.substr(us + 1);
    }
    std::vector<std::string> out;
    if (!country.empty() && !mod.empty())
        out.push_back(base + "_" + country + "@" + mod);
    if (!country.empty())
        out.push_back(base + "_" + country);
    if (!mod.empty())
        out.push_back(base + "@" + mod);
    out.push_back(base);
    return out;
}

DesktopEnv currentDesktopEnv() {
    DesktopEnv env;
    const char *cd = getenv("XDG_CURRENT_DESKTOP");
    env.desktops = split(cd ? cd : "", ':');
    std::string lang;
    for (const char *v : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        const char *s = getenv(v);
        if (s && *s) {
            lang = s;
            break;
        }
    }
    env.locales = localeNames(lang);
    const char *t = getenv("FLUXBOX_TERMINAL");
    env.terminal = t && *t ? t : "x-terminal-emulator";
    env.haveProgram = programInPath;
    return env;
}

const std::vector<std::pair<std::string, std::string>> &appCategories() {
    static const std::vector<std::pair<std::string, std::string>> cats = {
        {"AudioVideo", "Multimedia"}, {"Development", "Development"}, {"Education", "Education"},
        {"Game", "Games"},            {"Graphics", "Graphics"},       {"Network", "Internet"},
        {"Office", "Office"},         {"Science", "Science"},         {"Settings", "Settings"},
        {"System", "System"},         {"Utility", "Accessories"},     {"Wine", "Wine"},
    };
    return cats;
}

std::string execToCommand(const std::string &exec, const std::string &name, const std::string &icon,
                          const std::string &file) {
    std::string out;
    for (size_t i = 0; i < exec.size(); ++i) {
        if (exec[i] != '%') {
            out += exec[i];
            continue;
        }
        if (i + 1 >= exec.size())
            break; // a lone % at the end
        char c = exec[++i];
        switch (c) {
        case '%': out += '%'; break;
        case 'i':
            if (!icon.empty())
                out += "--icon " + shQuote(icon);
            break;
        case 'c': out += shQuote(name); break;
        case 'k':
            if (!file.empty())
                out += shQuote(file);
            break;
        default: break; // %f %F %u %U (nothing to open), deprecated and unknown codes
        }
    }
    return trim(out);
}

std::string execProgram(const std::string &exec) {
    // sh words: "..." (\ escapes \" \\ \$ \`), '...', \x
    std::vector<std::string> words;
    std::string cur;
    bool have = false;
    for (size_t i = 0; i < exec.size(); ++i) {
        char c = exec[i];
        if (c == ' ' || c == '\t' || c == '\n') {
            if (have)
                words.push_back(cur);
            cur.clear();
            have = false;
        } else if (c == '"') {
            have = true;
            for (++i; i < exec.size() && exec[i] != '"'; ++i) {
                if (exec[i] == '\\' && i + 1 < exec.size() && strchr("\"\\$`", exec[i + 1]))
                    ++i;
                cur += exec[i];
            }
        } else if (c == '\'') {
            have = true;
            for (++i; i < exec.size() && exec[i] != '\''; ++i)
                cur += exec[i];
        } else if (c == '\\' && i + 1 < exec.size()) {
            have = true;
            cur += exec[++i];
        } else {
            have = true;
            cur += c;
        }
    }
    if (have)
        words.push_back(cur);
    auto assignment = [](const std::string &w) {
        size_t eq = w.find('=');
        if (eq == std::string::npos || eq == 0)
            return false;
        for (size_t i = 0; i < eq; ++i)
            if (!(isalnum(static_cast<unsigned char>(w[i])) || w[i] == '_'))
                return false;
        return !isdigit(static_cast<unsigned char>(w[0]));
    };
    size_t i = 0;
    while (i < words.size() && assignment(words[i])) // FOO=1 prog (sh)
        ++i;
    if (i < words.size() && (words[i] == "env" || words[i] == "/usr/bin/env")) {
        ++i;
        while (i < words.size() && (assignment(words[i]) || (!words[i].empty() && words[i][0] == '-'))) {
            // options with a value: -u NAME, -C DIR (the value is not the program)
            if (words[i] == "-u" || words[i] == "-C" || words[i] == "--unset" || words[i] == "--chdir")
                ++i;
            ++i;
        }
    }
    return i < words.size() ? words[i] : std::string();
}

bool parseDesktopEntry(const std::string &text, const std::string &id, const DesktopEnv &env, DesktopApp &out,
                       const std::string &file) {
    std::map<std::string, std::string> kv; // keys as written, with [locale]
    bool main = false, seenMain = false;
    for (std::string line : split(text, '\n')) {
        line = trim(line);
        if (line.empty() || line[0] == '#')
            continue;
        if (line.front() == '[') {
            // only the first [Desktop Entry] group (actions come after it)
            if (seenMain && main)
                break;
            main = line == "[Desktop Entry]";
            seenMain = seenMain || main;
            continue;
        }
        if (!main)
            continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        std::string k = trim(line.substr(0, eq));
        if (!kv.count(k)) // the first one counts
            kv[k] = trim(line.substr(eq + 1));
    }
    auto get = [&](const std::string &k) -> std::string {
        auto it = kv.find(k);
        return it == kv.end() ? std::string() : it->second;
    };
    auto localized = [&](const std::string &k) -> std::string {
        for (const auto &l : env.locales) {
            auto it = kv.find(k + "[" + l + "]");
            if (it != kv.end() && !it->second.empty())
                return unescapeValue(it->second);
        }
        return unescapeValue(get(k));
    };
    if (get("Type") != "Application")
        return false;
    if (toLower(get("Hidden")) == "true" || toLower(get("NoDisplay")) == "true")
        return false;
    std::string exec = unescapeValue(get("Exec"));
    std::string name = localized("Name");
    if (trim(exec).empty() || trim(name).empty())
        return false;
    std::vector<std::string> only = splitList(get("OnlyShowIn")), notIn = splitList(get("NotShowIn"));
    if (!only.empty() && !anyIn(only, env.desktops))
        return false;
    if (anyIn(notIn, env.desktops))
        return false;
    std::string tryExec = unescapeValue(get("TryExec"));
    if (!tryExec.empty() && env.haveProgram && !env.haveProgram(tryExec))
        return false;
    // the program itself: not installed (Wine removed, an uninstalled
    // program's leftover entry) is not shown
    std::string prog = execProgram(exec);
    if (prog.empty())
        return false;
    std::string workDir = unescapeValue(get("Path"));
    if (prog.find('/') != std::string::npos && prog[0] != '/' && !workDir.empty())
        prog = workDir + "/" + prog; // ./game in Path=
    if (env.haveProgram && !env.haveProgram(prog))
        return false;

    out.id = id;
    out.name = trim(name);
    out.icon = unescapeValue(get("Icon"));
    out.categories = splitList(get("Categories"));
    out.category = categoryOf(out.categories);
    out.mimeTypes = splitList(get("MimeType"));
    std::string cmd = execToCommand(exec, out.name, out.icon, file);
    if (cmd.empty())
        return false;
    if (toLower(get("Terminal")) == "true")
        cmd = (env.terminal.empty() ? std::string("x-terminal-emulator") : env.terminal) + " -e " + cmd;
    if (!workDir.empty())
        cmd = "cd " + shQuote(workDir) + " && " + cmd;
    out.command = cmd;
    return true;
}

std::vector<DesktopApp> readApplications(const std::vector<std::string> &dirs, const DesktopEnv &env) {
    std::vector<DesktopApp> out;
    std::set<std::string> seen;
    for (const auto &d : dirs)
        scan(d, "", {}, env, seen, out);
    std::stable_sort(out.begin(), out.end(), [](const DesktopApp &a, const DesktopApp &b) {
        std::string la = toLower(a.name), lb = toLower(b.name);
        return la != lb ? la < lb : a.id < b.id;
    });
    return out;
}

std::string applicationsSignature(const std::vector<std::string> &dirs) {
    std::string sig;
    for (const auto &d : dirs)
        collectMtimes(d, 0, sig);
    return sig;
}

namespace {
struct AppsCache {
    bool loaded = false;
    std::string signature;
    std::vector<DesktopApp> apps;
};
AppsCache &appsCache() {
    static AppsCache c;
    return c;
}
} // namespace

const std::vector<DesktopApp> &cachedApplications(const std::vector<std::string> &dirs, const DesktopEnv &env) {
    AppsCache &c = appsCache();
    std::string sig = applicationsSignature(dirs);
    if (!c.loaded || sig != c.signature) {
        c.loaded = true;
        c.signature = sig;
        c.apps = readApplications(dirs, env);
    }
    return c.apps;
}

void forgetApplications() { appsCache().loaded = false; }

} // namespace fbwl
