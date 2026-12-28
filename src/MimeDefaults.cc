// MimeDefaults.cc - the user's default applications.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "MimeDefaults.hh"

#include "StringUtil.hh"

#include <algorithm>
#include <cstdlib>
#include <sstream>

namespace fbwl {

namespace {

std::vector<std::string> pathList(const char *v, const std::string &fallback) {
    std::vector<std::string> out;
    for (const std::string &d : split(v && *v ? v : fallback, ':'))
        if (!d.empty())
            out.push_back(d);
    return out;
}

} // namespace

MimeEnv currentMimeEnv() {
    MimeEnv e;
    const char *home = getenv("HOME");
    std::string h = home ? home : "";
    const char *ch = getenv("XDG_CONFIG_HOME"), *dh = getenv("XDG_DATA_HOME");
    e.configHome = ch && *ch ? ch : h + "/.config";
    e.dataHome = dh && *dh ? dh : h + "/.local/share";
    e.configDirs = pathList(getenv("XDG_CONFIG_DIRS"), "/etc/xdg");
    e.dataDirs = pathList(getenv("XDG_DATA_DIRS"), "/usr/local/share:/usr/share");
    for (const std::string &d : split(getenv("XDG_CURRENT_DESKTOP") ? getenv("XDG_CURRENT_DESKTOP") : "", ':'))
        if (!d.empty())
            e.desktops.push_back(toLower(d));
    return e;
}

std::vector<std::string> mimeappsFiles(const MimeEnv &e) {
    std::vector<std::string> out;
    auto dir = [&](const std::string &d) {
        for (const std::string &desk : e.desktops)
            out.push_back(d + "/" + desk + "-mimeapps.list");
        out.push_back(d + "/mimeapps.list");
    };
    dir(e.configHome);
    for (const std::string &d : e.configDirs)
        dir(d);
    dir(e.dataHome + "/applications");
    for (const std::string &d : e.dataDirs)
        dir(d + "/applications");
    for (const std::string &d : e.dataDirs)
        out.push_back(d + "/applications/defaults.list");
    return out;
}

std::vector<std::string> mimeappsDefaults(const std::string &text, const std::string &type) {
    std::vector<std::string> ids;
    bool inDefaults = false;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        std::string t = trim(line);
        if (t.empty() || t[0] == '#')
            continue;
        if (t[0] == '[') {
            inDefaults = t == "[Default Applications]";
            continue;
        }
        size_t eq = t.find('=');
        if (!inDefaults || eq == std::string::npos || trim(t.substr(0, eq)) != type)
            continue;
        for (const std::string &id : split(t.substr(eq + 1), ';'))
            if (!trim(id).empty())
                ids.push_back(trim(id));
    }
    return ids;
}

const DesktopApp *defaultAppFor(const std::vector<std::string> &types, const std::vector<std::string> &fileTexts,
                                const std::vector<DesktopApp> &apps) {
    auto byId = [&](std::string id) -> const DesktopApp * {
        if (id.size() > 8 && id.compare(id.size() - 8, 8, ".desktop") == 0)
            id.resize(id.size() - 8);
        for (const DesktopApp &a : apps)
            if (a.id == id)
                return &a;
        return nullptr;
    };
    for (const std::string &type : types) {
        for (const std::string &text : fileTexts)
            for (const std::string &id : mimeappsDefaults(text, type))
                if (const DesktopApp *a = byId(id))
                    return a;
        for (const DesktopApp &a : apps)
            if (std::find(a.mimeTypes.begin(), a.mimeTypes.end(), type) != a.mimeTypes.end())
                return &a;
    }
    return nullptr;
}

const DesktopApp *appWithCategory(const std::string &category, const std::vector<DesktopApp> &apps) {
    for (const DesktopApp &a : apps)
        if (std::find(a.categories.begin(), a.categories.end(), category) != a.categories.end())
            return &a;
    return nullptr;
}

std::vector<std::string> defaultKindTypes(const std::string &kind) {
    std::string k = toLower(trim(kind));
    if (k == "browser")
        return {"x-scheme-handler/https", "x-scheme-handler/http", "text/html"};
    if (k == "mail")
        return {"x-scheme-handler/mailto"};
    if (k == "files")
        return {"inode/directory"};
    return {};
}

} // namespace fbwl
