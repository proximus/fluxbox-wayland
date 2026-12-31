// Background.cc - the desktop background.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Background.hh"
#include "Output.hh"
#include "SceneImage.hh"
#include "Server.hh"
#include "StringUtil.hh"

#include <cctype>
#include <cstring>
#include <fstream>
#include <random>
#include <set>

namespace fbwl {

namespace {

// split a shell-ish command line honouring simple quotes
std::vector<std::string> shellWords(const std::string &s) {
    std::vector<std::string> out;
    std::string cur;
    bool in_s = false, in_d = false, have = false;
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c == '\'' && !in_d) {
            in_s = !in_s;
            have = true;
        } else if (c == '"' && !in_s) {
            in_d = !in_d;
            have = true;
        } else if (c == '\\' && !in_s && i + 1 < s.size()) {
            cur += s[++i];
            have = true;
        } else if (std::isspace(static_cast<unsigned char>(c)) && !in_s && !in_d) {
            if (have)
                out.push_back(cur);
            cur.clear();
            have = false;
        } else {
            cur += c;
            have = true;
        }
    }
    if (have)
        out.push_back(cur);
    return out;
}

bool isImageFile(const std::string &f) {
    std::string l = toLower(f);
    for (const char *ext : {".png", ".jpg", ".jpeg", ".gif", ".bmp", ".xpm", ".svg", ".webp", ".tif", ".tiff", ".jxl"}) {
        size_t n = strlen(ext);
        if (l.size() > n && l.compare(l.size() - n, n, ext) == 0)
            return true;
    }
    return false;
}

// a random picture in dir; not one of `taken` (another monitor shows it)
// while there are others
std::string randomImage(const std::string &dir, const std::set<std::string> &taken = {}) {
    std::vector<std::string> files;
    for (const auto &f : listDirectory(dir))
        if (isImageFile(f) && !isDirectory(dir + "/" + f))
            files.push_back(dir + "/" + f);
    if (files.empty()) {
        // only subfolders (e.g. one per resolution): fbsetbg -r picks one of
        // them on X11 and feh shows a picture from it; pick among them all
        for (const auto &d : listDirectory(dir)) {
            std::string sub = dir + "/" + d;
            if (!isDirectory(sub))
                continue;
            for (const auto &f : listDirectory(sub))
                if (isImageFile(f) && !isDirectory(sub + "/" + f))
                    files.push_back(sub + "/" + f);
        }
    }
    if (files.empty())
        return {};
    std::vector<std::string> free;
    for (const auto &f : files)
        if (!taken.count(f))
            free.push_back(f);
    if (!free.empty())
        files.swap(free);
    static std::mt19937 rng{std::random_device{}()};
    return files[std::uniform_int_distribution<size_t>(0, files.size() - 1)(rng)];
}

} // namespace

bool Background::handleCommand(const std::string &cmd, bool remember) {
    m_noPictures = false;
    auto w = shellWords(cmd);
    if (w.empty())
        return false;
    std::string prog = baseName(w[0]);
    if (prog == "fbsetbg") {
        // fbsetbg [-f|-c|-t|-a|-F|-C|-T|-A] file | -r dir | -R dir | -l
        FillMode mode = FillMode::Fill;
        bool random = false;
        std::string arg;
        for (size_t i = 1; i < w.size(); ++i) {
            const std::string &a = w[i];
            if (a == "-f" || a == "-F")
                mode = FillMode::Stretch;
            else if (a == "-c" || a == "-C")
                mode = FillMode::Center;
            else if (a == "-t" || a == "-T")
                mode = FillMode::Tile;
            else if (a == "-a" || a == "-A")
                mode = FillMode::Aspect;
            else if (a == "-r" || a == "-R")
                random = true;
            else if (a == "-l") {
                restoreLast();
                return true;
            } else if (a == "-p" || a == "-h" || a == "-i" || a == "-d")
                return true; // informational options
            else if (!a.empty() && a[0] != '-')
                arg = expandPath(a);
        }
        if (arg.empty())
            return true;
        if (random || isDirectory(arg)) {
            if (setRandom(arg, mode) && remember)
                saveLast(mode == FillMode::Aspect ? "$aspect" : mode == FillMode::Center ? "$center"
                         : mode == FillMode::Tile ? "$tile" : "$full", true, arg);
        } else {
            setWallpaper(arg, mode, remember);
        }
        return true;
    }
    if (prog == "feh") {
        // feh --bg-scale|--bg-fill|--bg-center|--bg-tile|--bg-max file
        FillMode mode = FillMode::Fill;
        bool is_bg = false, random = false;
        std::string arg;
        for (size_t i = 1; i < w.size(); ++i) {
            const std::string &a = w[i];
            if (a == "--bg-scale") {
                mode = FillMode::Stretch;
                is_bg = true;
            } else if (a == "--bg-fill") {
                mode = FillMode::Fill;
                is_bg = true;
            } else if (a == "--bg-center") {
                mode = FillMode::Center;
                is_bg = true;
            } else if (a == "--bg-tile") {
                mode = FillMode::Tile;
                is_bg = true;
            } else if (a == "--bg-max") {
                mode = FillMode::Aspect;
                is_bg = true;
            } else if (a == "--randomize" || a == "-z") {
                random = true;
            } else if (!a.empty() && a[0] != '-') {
                arg = expandPath(a);
            }
        }
        if (!is_bg)
            return false;
        if (!arg.empty()) {
            if (random || isDirectory(arg))
                setRandom(arg, mode);
            else
                setWallpaper(arg, mode, remember);
        }
        return true;
    }
    if (prog == "swaybg" || prog == "hsetroot" || prog == "xsetroot" || prog == "esetroot" ||
        prog == "Esetroot" || prog == "display" || prog == "nitrogen") {
        // swaybg is a real wayland client: let it run. The X ones cannot work.
        if (prog == "swaybg")
            return false;
        if (prog == "xsetroot" && w.size() > 2 && w[1] == "-solid") {
            if (auto c = Color::parse(w[2])) {
                clearWallpaper();
                for (Output *o : m_server.outputs) {
                    float col[4] = {float(c->rf()), float(c->gf()), float(c->bf()), 1.0f};
                    wlr_scene_rect_set_color(o->backgroundRect, col);
                    o->background->clear();
                }
            }
        }
        return true;
    }
    return false;
}

void Background::setWallpaper(const std::string &path, FillMode mode, bool remember) {
    wlr_log(WLR_INFO, "background: %s", path.c_str());
    m_path = path;
    m_mode = mode;
    m_randomPerOutput = false;
    render();
    if (remember) {
        const char *flag = mode == FillMode::Stretch ? "$full" : mode == FillMode::Center ? "$center"
                         : mode == FillMode::Tile ? "$tile" : mode == FillMode::Aspect ? "$aspect" : "$full";
        saveLast(flag, false, path);
    }
}

bool Background::setRandom(const std::string &dir, FillMode mode) {
    // like fbsetbg -r: pictures directly in dir (a folder with only
    // subfolders gives nothing, the caller falls back to the last wallpaper)
    if (randomImage(dir).empty()) {
        wlr_log(WLR_INFO, "background: no pictures in %s", dir.c_str());
        m_noPictures = true;
        return false;
    }
    wlr_log(WLR_INFO, "background: random from %s", dir.c_str());
    m_randomDir = dir;
    m_mode = mode;
    m_randomPerOutput = true;
    m_randomPick.clear(); // a new pick for each monitor
    m_path = dir;
    render();
    return true;
}

void Background::clearWallpaper() {
    m_path.clear();
    m_randomPerOutput = false;
    render();
}

void Background::saveLast(const std::string &mode_flag, bool random, const std::string &arg) {
    // same format as fbsetbg: "<random?> <mode>|<file or dir>||<display>"
    std::string file = m_server.fluxboxDir() + "/lastwallpaper.wayland";
    std::ofstream f(file);
    if (!f)
        return;
    f << "# written by fluxbox-wayland, fbsetbg compatible\n";
    // under the home directory as ~/...: the file may be shared between
    // computers where the user name (and so the home) differs
    f << (random ? "random " : "") << mode_flag << "|" << homeRelative(arg, homeDir()) << "||wayland\n";
}

void Background::restoreLast() {
    // our own file first, then fbsetbg's
    for (const char *name : {"lastwallpaper.wayland", "lastwallpaper"}) {
        bool ok = false;
        std::string text = readFile(m_server.fluxboxDir() + "/" + name, &ok);
        if (!ok)
            continue;
        for (const auto &line : split(text, '\n')) {
            if (line.empty() || line[0] == '#')
                continue;
            auto parts = split(line, '|', false);
            if (parts.size() < 2)
                continue;
            std::string head = parts[0];
            std::string arg = expandPath(parts[1]);
            bool random = head.find("random") != std::string::npos;
            FillMode mode = FillMode::Fill;
            if (head.find("$full") != std::string::npos)
                mode = FillMode::Stretch;
            else if (head.find("$center") != std::string::npos)
                mode = FillMode::Center;
            else if (head.find("$tile") != std::string::npos)
                mode = FillMode::Tile;
            else if (head.find("$aspect") != std::string::npos)
                mode = FillMode::Aspect;
            if (arg.empty() || !fileExists(arg))
                continue;
            if (random || isDirectory(arg)) {
                if (!setRandom(arg, mode))
                    continue;
            } else {
                setWallpaper(arg, mode, false);
            }
            return;
        }
    }
}

void Background::render() {
    for (Output *o : m_server.outputs)
        render(o);
}

void Background::render(Output *o) {
    if (!o || o->box.width <= 0)
        return;
    const BackgroundTheme &bg = m_server.theme.background;
    std::string path = m_path;
    if (m_randomPerOutput) {
        std::string &pick = m_randomPick[o->name()];
        if (pick.empty() || !fileExists(pick)) { // new monitor, or the file is gone
            // like fbsetbg -r for each head: a picture of its own while the
            // folder has enough
            std::set<std::string> taken;
            for (Output *other : m_server.outputs)
                if (other != o)
                    if (auto it = m_randomPick.find(other->name()); it != m_randomPick.end() && !it->second.empty())
                        taken.insert(it->second);
            pick = randomImage(m_randomDir, taken);
            wlr_log(WLR_INFO, "background: %s shows %s", o->name().c_str(), pick.c_str());
        }
        path = pick;
    }
    double scale = o->wlr->scale;
    if (!path.empty()) {
        int pw = static_cast<int>(o->box.width * scale), ph = static_cast<int>(o->box.height * scale);
        cairo_surface_t *img = loadImage(path);
        if (img) {
            FillMode mode = m_mode;
            o->background->draw(o->box.width, o->box.height, scale, [&](cairo_t *cr) {
                cairo_set_source_rgb(cr, 0, 0, 0);
                cairo_paint(cr);
                paintImage(cr, img, o->box.width, o->box.height, mode);
            });
            cairo_surface_destroy(img);
            (void)pw;
            (void)ph;
            return;
        }
        wlr_log(WLR_ERROR, "cannot load wallpaper %s", path.c_str());
    }
    if (bg.present && !bg.none) {
        if (!bg.pixmap.empty()) {
            FillMode mode = bg.mode == "tiled" ? FillMode::Tile : bg.mode == "centered" ? FillMode::Center
                          : bg.mode == "aspect" ? FillMode::Aspect : FillMode::Fill;
            if (cairo_surface_t *img = loadImage(bg.pixmap)) {
                o->background->draw(o->box.width, o->box.height, scale, [&](cairo_t *cr) {
                    bg.texture.render(cr, 0, 0, o->box.width, o->box.height, 1.0);
                    paintImage(cr, img, o->box.width, o->box.height, mode);
                });
                cairo_surface_destroy(img);
                return;
            }
        }
        o->background->draw(o->box.width, o->box.height, 1.0, [&](cairo_t *cr) {
            // gradients over a whole monitor are expensive; render at 1x
            bg.texture.render(cr, 0, 0, o->box.width, o->box.height, 1.0);
        });
        return;
    }
    // no style background and no wallpaper: a plain dark grey like fluxbox' default root
    o->background->clear();
    float col[4] = {0.18f, 0.23f, 0.28f, 1.0f};
    wlr_scene_rect_set_color(o->backgroundRect, col);
}

} // namespace fbwl
