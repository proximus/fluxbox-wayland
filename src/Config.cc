// Config.cc - the fluxbox "init" resource file.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Config.hh"
#include "StringUtil.hh"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <unistd.h>

namespace fbwl {

bool Config::load(const std::string &path) {
    ++m_generation;
    m_path = expandPath(path);
    m_db.clear();
    m_wayland.clear();
    bool ok = m_db.mergeFile(m_path);
    m_waylandPath = fluxboxDir() + "/init-wayland";
    m_wayland.mergeFile(m_waylandPath);
    return ok;
}

bool Config::save() const {
    // Rewrite only what changed: keep the user's ordering, alignment and
    // comments, so the file stays usable (and diffable) with X11 fluxbox.
    if (m_path.empty())
        return false;
    auto entries = m_db.exactEntries();
    std::vector<bool> written(entries.size(), false);
    auto lookup = [&](const std::string &key) -> int {
        for (size_t i = 0; i < entries.size(); ++i)
            if (entries[i].first == key)
                return static_cast<int>(i);
        return -1;
    };

    bool ok = false;
    std::string orig = readFile(m_path, &ok);
    std::string out;
    bool changed = false;
    if (ok) {
        size_t pos = 0;
        while (pos < orig.size()) {
            size_t end = orig.find('\n', pos);
            bool has_nl = end != std::string::npos;
            if (!has_nl)
                end = orig.size();
            std::string line = orig.substr(pos, end - pos);
            pos = end + 1;
            std::string t = trim(line);
            size_t colon = line.find(':');
            if (t.empty() || t[0] == '!' || t[0] == '#' || colon == std::string::npos) {
                out += line + (has_nl ? "\n" : "");
                continue;
            }
            std::string key = trim(line.substr(0, colon));
            int idx = lookup(key);
            if (idx < 0) {
                out += line + (has_nl ? "\n" : "");
                continue;
            }
            written[idx] = true;
            size_t vstart = line.find_first_not_of(" \t", colon + 1);
            std::string old_val = vstart == std::string::npos ? "" : trim(line.substr(vstart));
            if (old_val == entries[idx].second) {
                out += line + (has_nl ? "\n" : ""); // untouched, byte for byte
                continue;
            }
            std::string prefix = vstart == std::string::npos ? line.substr(0, colon + 1) + " "
                                                             : line.substr(0, vstart);
            out += prefix + entries[idx].second + "\n";
            changed = true;
        }
    }
    // new keys go to the end, aligned like fluxbox does (value in column 44)
    for (size_t i = 0; i < entries.size(); ++i) {
        if (written[i])
            continue;
        std::string key = entries[i].first + ":";
        key.resize(std::max(key.size() + 1, size_t(44)), ' ');
        out += key + entries[i].second + "\n";
        changed = true;
    }
    if (ok && !changed)
        return true;
    std::string tmp = m_path + ".tmp";
    {
        std::ofstream f(tmp);
        if (!f)
            return false;
        f << out;
        if (!f)
            return false;
    }
    return std::rename(tmp.c_str(), m_path.c_str()) == 0;
}

std::string Config::fluxboxDir() const {
    if (m_path.empty())
        return expandPath("~/.fluxbox");
    return dirName(m_path);
}

std::string Config::str(const std::string &name, const std::string &def) const {
    if (auto v = m_wayland.get(name))
        return *v;
    if (auto v = m_db.get(name))
        return *v;
    return def;
}

int Config::integer(const std::string &name, int def) const {
    if (auto i = toInt(str(name)))
        return *i;
    return def;
}

bool Config::boolean(const std::string &name, bool def) const {
    std::string v = str(name);
    return v.empty() ? def : toBool(v, def);
}

void Config::set(const std::string &name, const std::string &value) {
    ++m_generation;
    m_db.set(name, value);
}

bool Config::setWayland(const std::string &name, const std::string &value) {
    ++m_generation;
    m_wayland.set(name, value);
    if (m_waylandPath.empty())
        return false;
    return setFileResource(m_waylandPath, name, value,
                           "! ~/.fluxbox/init-wayland: settings for the Wayland session only");
}

// a resource's line set to value (nullptr: its lines taken out), the rest
// of the file kept; written to a temporary file and renamed
static bool rewriteResource(const std::string &path, const std::string &name, const std::string *value,
                            const std::string &header) {
    bool ok = false;
    std::string text = readFile(path, &ok);
    if (!ok && !value)
        return true; // no file: nothing to take out
    std::vector<std::string> lines;
    if (ok)
        lines = split(text, '\n', false);
    if (!lines.empty() && lines.back().empty())
        lines.pop_back();
    std::string line = value ? name + ":\t" + *value : std::string();
    bool found = false;
    std::vector<size_t> drop;
    for (size_t i = 0; i < lines.size(); ++i) {
        std::string &l = lines[i];
        size_t b = l.find_first_not_of(" \t");
        if (b == std::string::npos || l[b] == '!' || l[b] == '#')
            continue;
        size_t colon = l.find(':', b);
        if (colon == std::string::npos)
            continue;
        std::string key = l.substr(b, colon - b);
        while (!key.empty() && (key.back() == ' ' || key.back() == '\t'))
            key.pop_back();
        if (key == name) {
            if (!value)
                drop.push_back(i);
            else if (!found)
                l = line;
            else
                l = "! " + l + "   (replaced by the line above)";
            found = true;
        }
    }
    for (auto it = drop.rbegin(); it != drop.rend(); ++it)
        lines.erase(lines.begin() + static_cast<long>(*it));
    if (!value && drop.empty())
        return true; // not there: nothing to write
    if (value && !found) {
        if (lines.empty() && !header.empty())
            lines.push_back(header);
        lines.push_back(line);
    }
    std::string out;
    for (const auto &l : lines)
        out += l + "\n";
    std::string tmp = path + ".tmp";
    FILE *f = fopen(tmp.c_str(), "w");
    if (!f)
        return false;
    bool written = fwrite(out.data(), 1, out.size(), f) == out.size();
    written = fclose(f) == 0 && written;
    if (!written || rename(tmp.c_str(), path.c_str()) != 0) {
        unlink(tmp.c_str());
        return false;
    }
    return true;
}

bool setFileResource(const std::string &path, const std::string &name, const std::string &value,
                     const std::string &header) {
    return rewriteResource(path, name, &value, header);
}

bool removeFileResource(const std::string &path, const std::string &name) {
    return rewriteResource(path, name, nullptr, {});
}

std::string Config::pathOf(const std::string &name, const std::string &def) const {
    std::string v = str(name);
    if (v.empty())
        v = def;
    std::string p = expandPath(v);
    // fluxbox allows paths relative to the init file's directory
    if (!p.empty() && p[0] != '/')
        p = fluxboxDir() + "/" + p;
    return p;
}

std::string Config::styleFile() const {
    std::string v = str("session.styleFile");
    if (v.empty())
        return {};
    std::string p = expandPath(v);
    if (!p.empty() && p[0] != '/')
        p = fluxboxDir() + "/" + p;
    if (!fileExists(p)) {
        // Styles referenced from /usr/share/fluxbox may not be installed on
        // a wayland-only system; fall back to our own copy of the styles.
        std::string name = baseName(p);
        const char *env_dir = getenv("FBWL_STYLES_DIR");
        for (const std::string &dir : {std::string(env_dir ? env_dir : ""), std::string(FBWL_DATADIR) + "/styles",
                                       std::string("/usr/share/fluxbox/styles"),
                                       expandPath("~/.fluxbox/styles")}) {
            if (fileExists(dir + "/" + name))
                return dir + "/" + name;
        }
    }
    return p;
}

std::vector<std::string> Config::workspaceNames() const {
    return split(scr("workspaceNames"), ',', false);
}

} // namespace fbwl
