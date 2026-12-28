// IconTheme.cc - finding icons by name in freedesktop icon themes.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "IconTheme.hh"
#include "StringUtil.hh"

#include <algorithm>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <map>

namespace fbwl {

namespace {

struct ThemeDir {
    std::string path;
    int size = 0, scale = 1, minSize = 0, maxSize = 0, threshold = 2;
    enum { Fixed, Scalable, Threshold } type = Threshold;
};

struct Theme {
    bool found = false;
    std::vector<std::string> inherits;
    std::vector<ThemeDir> dirs;
};

// a minimal reader of index.theme (desktop entry format)
Theme readTheme(const std::string &name, const std::vector<std::string> &bases) {
    Theme t;
    for (const auto &b : bases) {
        bool ok = false;
        std::string text = readFile(b + "/" + name + "/index.theme", &ok);
        if (!ok)
            continue;
        std::map<std::string, std::map<std::string, std::string>> groups;
        std::string group;
        for (std::string line : split(text, '\n')) {
            line = trim(line);
            if (line.empty() || line[0] == '#')
                continue;
            if (line.front() == '[' && line.back() == ']') {
                group = line.substr(1, line.size() - 2);
                continue;
            }
            size_t eq = line.find('=');
            if (eq != std::string::npos)
                groups[group][trim(line.substr(0, eq))] = trim(line.substr(eq + 1));
        }
        auto &main = groups["Icon Theme"];
        t.found = true;
        for (const auto &p : split(main["Inherits"], ','))
            if (!trim(p).empty())
                t.inherits.push_back(trim(p));
        std::string dirs = main["Directories"];
        if (!main["ScaledDirectories"].empty())
            dirs += "," + main["ScaledDirectories"];
        for (const auto &d : split(dirs, ',')) {
            std::string dn = trim(d);
            if (dn.empty() || !groups.count(dn))
                continue;
            auto &g = groups[dn];
            ThemeDir td;
            td.path = dn;
            td.size = atoi(g["Size"].c_str());
            td.scale = g["Scale"].empty() ? 1 : std::max(1, atoi(g["Scale"].c_str()));
            std::string type = toLower(g["Type"]);
            td.type = type == "fixed" ? ThemeDir::Fixed : type == "scalable" ? ThemeDir::Scalable : ThemeDir::Threshold;
            td.minSize = g["MinSize"].empty() ? td.size : atoi(g["MinSize"].c_str());
            td.maxSize = g["MaxSize"].empty() ? td.size : atoi(g["MaxSize"].c_str());
            td.threshold = g["Threshold"].empty() ? 2 : atoi(g["Threshold"].c_str());
            if (td.size > 0)
                t.dirs.push_back(td);
        }
        break; // the first index.theme found describes the theme
    }
    return t;
}

const Theme &theme(const std::string &name, const std::vector<std::string> &bases) {
    static std::map<std::string, Theme> cache;
    std::string key = name;
    for (const auto &b : bases)
        key += "|" + b;
    auto it = cache.find(key);
    if (it == cache.end())
        it = cache.emplace(key, readTheme(name, bases)).first;
    return it->second;
}

// the spec's DirectoryMatchesSize / DirectorySizeDistance
bool matches(const ThemeDir &d, int size, int scale) {
    if (d.scale != scale)
        return false;
    switch (d.type) {
    case ThemeDir::Fixed: return d.size == size;
    case ThemeDir::Scalable: return d.minSize <= size && size <= d.maxSize;
    default: return d.size - d.threshold <= size && size <= d.size + d.threshold;
    }
}

int distance(const ThemeDir &d, int size, int scale) {
    int s = size * scale;
    switch (d.type) {
    case ThemeDir::Fixed: return std::abs(d.size * d.scale - s);
    case ThemeDir::Scalable:
        if (s < d.minSize * d.scale)
            return d.minSize * d.scale - s;
        if (s > d.maxSize * d.scale)
            return s - d.maxSize * d.scale;
        return 0;
    default:
        if (s < (d.size - d.threshold) * d.scale)
            return d.minSize * d.scale - s;
        if (s > (d.size + d.threshold) * d.scale)
            return s - d.maxSize * d.scale;
        return 0;
    }
}

const char *const kExts[] = {".png", ".svg", ".xpm"};

std::string inDir(const std::string &dir, const std::string &name) {
    for (const char *e : kExts) {
        std::string p = dir + "/" + name + e;
        if (fileExists(p) && !isDirectory(p))
            return p;
    }
    return {};
}

std::string lookupInTheme(const std::string &name, int size, int scale, const std::string &tn,
                          const std::vector<std::string> &bases) {
    const Theme &t = theme(tn, bases);
    if (!t.found)
        return {};
    for (const ThemeDir &d : t.dirs)
        if (matches(d, size, scale))
            for (const auto &b : bases)
                if (auto p = inDir(b + "/" + tn + "/" + d.path, name); !p.empty())
                    return p;
    std::string best;
    int best_d = INT_MAX;
    for (const ThemeDir &d : t.dirs) {
        int dist = distance(d, size, scale);
        if (dist >= best_d)
            continue;
        for (const auto &b : bases)
            if (auto p = inDir(b + "/" + tn + "/" + d.path, name); !p.empty()) {
                best = p;
                best_d = dist;
                break;
            }
    }
    return best;
}

// the data directories: $XDG_DATA_HOME, $XDG_DATA_DIRS, snap's and flatpak's
std::vector<std::string> dataDirs() {
    std::vector<std::string> out;
    std::string home = getenv("HOME") ? getenv("HOME") : "";
    const char *dh = getenv("XDG_DATA_HOME");
    out.push_back(dh && *dh ? std::string(dh) : home + "/.local/share");
    const char *dd = getenv("XDG_DATA_DIRS");
    for (const auto &d : split(dd && *dd ? dd : "/usr/local/share:/usr/share", ':'))
        if (!d.empty())
            out.push_back(d);
    // a session started without the profile scripts may not have these
    for (const std::string &d : {std::string("/var/lib/snapd/desktop"), home + "/.local/share/flatpak/exports/share",
                                 std::string("/var/lib/flatpak/exports/share")})
        if (std::find(out.begin(), out.end(), d) == out.end())
            out.push_back(d);
    return out;
}

// desktop entries: their id (file name, subdirectories joined with '-')
// and StartupWMClass, lower case, to the Icon= of the first one found
struct DesktopIndex {
    std::map<std::string, std::string> byId, byWmClass;
};

void readDesktopEntry(const std::string &path, const std::string &id, DesktopIndex &ix) {
    bool ok = false;
    std::string text = readFile(path, &ok);
    if (!ok)
        return;
    std::string icon, wmclass;
    bool main = false, hidden = false;
    for (std::string line : split(text, '\n')) {
        line = trim(line);
        if (line.empty() || line[0] == '#')
            continue;
        if (line.front() == '[') {
            main = line == "[Desktop Entry]";
            continue;
        }
        if (!main)
            continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        if (k == "Icon")
            icon = v;
        else if (k == "StartupWMClass")
            wmclass = v;
        else if (k == "Hidden")
            hidden = toLower(v) == "true";
    }
    // a Hidden entry hides the ones of the same id in later directories
    std::string lid = toLower(id);
    if (!ix.byId.count(lid))
        ix.byId[lid] = hidden ? std::string() : icon;
    if (!hidden && !icon.empty() && !wmclass.empty() && !ix.byWmClass.count(toLower(wmclass)))
        ix.byWmClass[toLower(wmclass)] = icon;
}

void scanApplications(const std::string &dir, const std::string &prefix, DesktopIndex &ix, int depth) {
    for (const auto &name : listDirectory(dir)) {
        std::string p = dir + "/" + name;
        if (isDirectory(p)) {
            if (depth < 3)
                scanApplications(p, prefix + name + "-", ix, depth + 1);
            continue;
        }
        const std::string ext = ".desktop";
        if (name.size() > ext.size() && name.compare(name.size() - ext.size(), ext.size(), ext) == 0)
            readDesktopEntry(p, prefix + name.substr(0, name.size() - ext.size()), ix);
    }
}

std::map<std::string, DesktopIndex> &desktopIndexCache() {
    static std::map<std::string, DesktopIndex> c;
    return c;
}

const DesktopIndex &desktopIndex(const std::vector<std::string> &dirs) {
    std::string key;
    for (const auto &d : dirs)
        key += d + "|";
    auto &c = desktopIndexCache();
    auto it = c.find(key);
    if (it == c.end()) {
        DesktopIndex ix;
        for (const auto &d : dirs)
            scanApplications(d, "", ix, 0);
        it = c.emplace(key, std::move(ix)).first;
    }
    return it->second;
}

} // namespace

std::vector<std::string> applicationDirs() {
    std::vector<std::string> out;
    for (const auto &d : dataDirs())
        out.push_back(d + "/applications");
    return out;
}

void clearDesktopEntryCache() { desktopIndexCache().clear(); }

std::string desktopEntryIcon(const std::string &appId, const std::string &instance,
                             const std::vector<std::string> &dirs) {
    const DesktopIndex &ix = desktopIndex(dirs);
    for (const std::string &n : {appId, instance}) {
        std::string l = toLower(n);
        if (l.empty())
            continue;
        if (auto it = ix.byId.find(l); it != ix.byId.end())
            return it->second;
        if (auto it = ix.byWmClass.find(l); it != ix.byWmClass.end())
            return it->second;
    }
    // reverse DNS ids for a short app id: org.gnome.Nautilus for "nautilus"
    for (const std::string &n : {appId, instance}) {
        std::string l = toLower(n);
        if (l.empty() || l.find('.') != std::string::npos)
            continue;
        for (const auto &[id, icon] : ix.byId)
            if (!icon.empty() && id.size() > l.size() + 1 && id.compare(id.size() - l.size(), l.size(), l) == 0 &&
                id[id.size() - l.size() - 1] == '.')
                return icon;
    }
    return {};
}

std::string findAppIcon(const std::string &appId, const std::string &instance, int size, int scale,
                        const std::string &theme, const std::vector<std::string> &bases,
                        const std::vector<std::string> &appDirs) {
    std::vector<std::string> names;
    std::string entry = desktopEntryIcon(appId, instance, appDirs);
    if (!entry.empty() && entry[0] != '/') {
        // Icon= should be a name, some entries give a file name
        for (const char *e : {".png", ".svg", ".xpm"}) {
            size_t n = strlen(e);
            if (entry.size() > n && toLower(entry.substr(entry.size() - n)) == e) {
                entry.resize(entry.size() - n);
                break;
            }
        }
    }
    for (const std::string &n : {entry, appId, toLower(appId), instance, toLower(instance)})
        if (!n.empty() && std::find(names.begin(), names.end(), n) == names.end())
            names.push_back(n);
    for (const auto &n : names) {
        // only a desktop entry gives a path; an app id is never one
        if (n[0] == '/' && n != entry)
            continue;
        if (n.find('/') != std::string::npos && n[0] != '/')
            continue;
        if (auto p = findIcon(n, size, scale, theme, {}, bases); !p.empty())
            return p;
    }
    return {};
}

std::vector<std::string> iconBaseDirs() {
    std::vector<std::string> out;
    std::string home = getenv("HOME") ? getenv("HOME") : "";
    if (!home.empty())
        out.push_back(home + "/.icons");
    for (const auto &d : dataDirs())
        out.push_back(d + "/icons");
    return out;
}

std::string findIcon(const std::string &name, int size, int scale, const std::string &tn,
                     const std::vector<std::string> &extra, const std::vector<std::string> &bases) {
    if (name.empty())
        return {};
    if (name[0] == '/')
        return fileExists(name) && !isDirectory(name) ? name : std::string();
    // the theme chain: the theme, what it inherits (depth first), hicolor
    std::vector<std::string> chain;
    std::vector<std::string> todo = {tn.empty() ? "hicolor" : tn};
    while (!todo.empty() && chain.size() < 32) {
        std::string t = todo.front();
        todo.erase(todo.begin());
        if (std::find(chain.begin(), chain.end(), t) != chain.end())
            continue;
        chain.push_back(t);
        const Theme &th = theme(t, bases);
        todo.insert(todo.begin(), th.inherits.begin(), th.inherits.end());
    }
    if (std::find(chain.begin(), chain.end(), "hicolor") == chain.end())
        chain.push_back("hicolor");
    // an application's own directories first
    for (const auto &e : extra) {
        if (e.empty())
            continue;
        for (const auto &t : chain)
            if (auto p = lookupInTheme(name, size, scale, t, {e}); !p.empty())
                return p;
        if (auto p = inDir(e, name); !p.empty())
            return p;
    }
    for (const auto &t : chain)
        if (auto p = lookupInTheme(name, size, scale, t, bases); !p.empty())
            return p;
    if (auto p = inDir("/usr/share/pixmaps", name); !p.empty())
        return p;
    return {};
}

std::string findIconWithFallbacks(const std::string &name, int size, int scale, const std::string &tn,
                                  const std::vector<std::string> &extra, const std::vector<std::string> &bases) {
    if (name.empty() || name[0] == '/')
        return findIcon(name, size, scale, tn, extra, bases);
    const std::string sym = "-symbolic";
    bool symbolic = name.size() > sym.size() && name.compare(name.size() - sym.size(), sym.size(), sym) == 0;
    std::string base = symbolic ? name.substr(0, name.size() - sym.size()) : name;
    for (std::string n = base; !n.empty();) {
        for (const std::string &cand : symbolic ? std::vector<std::string>{n + sym, n} : std::vector<std::string>{n, n + sym})
            if (auto p = findIcon(cand, size, scale, tn, extra, bases); !p.empty())
                return p;
        size_t dash = n.rfind('-');
        if (dash == std::string::npos || dash == 0)
            break;
        n.resize(dash);
    }
    return {};
}

bool isSymbolicIcon(const std::string &path) {
    std::string stem = baseName(path);
    size_t dot = stem.rfind('.');
    if (dot != std::string::npos)
        stem.resize(dot);
    const std::string sym = "-symbolic";
    return stem.size() > sym.size() && stem.compare(stem.size() - sym.size(), sym.size(), sym) == 0;
}

SurfacePtr loadThemedIcon(const std::string &name, int px, const std::string &theme,
                          const std::vector<std::string> &extraDirs, const double rgb[3]) {
    if (name.empty() || px <= 0)
        return nullptr;
    std::string path = findIconWithFallbacks(name, px, 1, theme, extraDirs);
    if (path.empty())
        return nullptr;
    SurfacePtr icon(loadImage(path, px, px));
    if (!icon || !isSymbolicIcon(path))
        return icon;
    // monochrome: in the colour, its shape from the alpha
    int w = cairo_image_surface_get_width(icon.get()), h = cairo_image_surface_get_height(icon.get());
    SurfacePtr s(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h));
    cairo_t *cr = cairo_create(s.get());
    cairo_set_source_rgb(cr, rgb[0], rgb[1], rgb[2]);
    cairo_mask_surface(cr, icon.get(), 0, 0);
    cairo_destroy(cr);
    return s;
}

} // namespace fbwl
