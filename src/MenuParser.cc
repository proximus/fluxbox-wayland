// MenuParser.cc - builds Menu objects from fluxbox menu files and the
// dynamic menus (workspaces, window menu, styles, wallpapers, config).
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Background.hh"
#include "Client.hh"
#include "IdlePolicy.hh"
#include "InputConfig.hh"
#include "KeyboardConfig.hh"
#include "Logind.hh"
#include "ClientPattern.hh"
#include "DefaultFiles.hh"
#include "DesktopApps.hh"
#include "IconTheme.hh"
#include "Menu.hh"
#include "Corners.hh"
#include "MenuFile.hh"
#include "Output.hh"
#include "Remember.hh"
#include "ScreenIdle.hh"
#include "Slit.hh"
#include "Audio.hh"
#include "StringUtil.hh"
#include "Toolbar.hh"
#include "ToolbarSettings.hh"
#include "TextDialog.hh"
#include "Window.hh"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>

namespace fbwl {

namespace {

bool isImage(const std::string &f) {
    std::string l = toLower(f);
    for (const char *ext : {".png", ".jpg", ".jpeg", ".gif", ".bmp", ".xpm", ".svg", ".webp", ".tif", ".tiff", ".jxl"})
        if (l.size() > strlen(ext) && l.compare(l.size() - strlen(ext), strlen(ext), ext) == 0)
            return true;
    return false;
}

// fluxbox lists the files of [stylesdir], [stylesmenu] and [wallpapers]
// directly in the menu they are in; a missing directory adds nothing
bool listable(const std::string &dir, const std::string &f) {
    return !f.empty() && f[0] != '.' && f.back() != '~' && fileExists(dir + "/" + f) &&
           !isDirectory(dir + "/" + f);
}

void addStyles(Menu &m, const std::string &dir) {
    std::string d = expandPath(dir);
    if (!isDirectory(d))
        return;
    for (const auto &f : listDirectory(d)) {
        std::string path = d + "/" + f;
        // a style is a file, or a directory with theme.cfg / style.cfg
        if (!listable(d, f) && !fileExists(path + "/theme.cfg") && !fileExists(path + "/style.cfg"))
            continue;
        auto &it = m.addAction(f, [path](Server &s, CmdContext &) { s.setStyle(path); });
        it.selected = [&s = m.server, path] { return s.theme.stylePath() == path; };
        it.closeOnActivate = false; // the menu stays open to try the next one
    }
}

void addWallpapers(Menu &m, const std::string &dir, const std::string &cmd) {
    std::string d = expandPath(dir);
    if (!isDirectory(d))
        return;
    std::string command = cmd.empty() ? "fbsetbg" : cmd;
    for (const auto &f : listDirectory(d)) {
        if (!listable(d, f) || !isImage(f))
            continue;
        std::string path = d + "/" + f;
        m.addAction(f, [command, path](Server &s, CmdContext &) {
            std::string full = command + " '" + path + "'";
            if (!s.background || !s.background->handleCommand(full))
                s.spawn(full);
        });
    }
}

// fluxbox' Configuration menu (ConfigMenu.cc), with the options this
// compositor implements. Like fluxbox every change is saved to the init file
// and then applied (reconfigure reads the file again).
void setAndApply(Server &s, const std::string &res, const std::string &value) {
    s.config.setScr(res, value);
    s.saveRC();
    s.reconfigure();
}

void addToggle(Menu &m, const std::string &label, const std::string &res, bool def) {
    auto &it = m.addAction(label, [res, def](Server &s, CmdContext &) {
        setAndApply(s, res, s.config.scrBool(res, def) ? "false" : "true");
    });
    it.selected = [&s = m.server, res, def] { return s.config.scrBool(res, def); };
    it.closeOnActivate = false;
}

void addChoice(Menu &m, const std::string &label, const std::string &res, const std::string &value,
               const std::string &def) {
    auto &it = m.addAction(label, [res, value](Server &s, CmdContext &) { setAndApply(s, res, value); });
    it.selected = [&s = m.server, res, value, def] { return iequals(s.config.scr(res, def), value); };
    it.closeOnActivate = false;
}

// On Head: the monitor the toolbar or slit is on (toolbar.onhead,
// slit.onhead), Head 1 the left one, like fluxbox' heads; fluxbox' All Heads
// (one toolbar across all monitors) is not there: monitors on Wayland can
// have each their own scale
std::unique_ptr<Menu> onHeadMenu(Server &s, const std::string &title, const std::string &res, int def) {
    auto m = std::make_unique<Menu>(s, title);
    for (int i = 1; i <= static_cast<int>(s.outputs.size()); ++i) {
        auto &it = m->addAction("Head " + std::to_string(i), [res, i](Server &s, CmdContext &) {
            setAndApply(s, res, std::to_string(i));
        });
        // 0 (fluxbox: all heads) is the first one here
        it.selected = [&s, res, def, i] { return std::max(1, s.config.scrInt(res, def)) == i; };
        it.closeOnActivate = false;
    }
    return m;
}

std::unique_ptr<Menu> alphaMenu(Server &s, const std::string &title, const std::string &res) {
    auto m = std::make_unique<Menu>(s, title);
    for (int pct : {100, 90, 80, 70, 60, 50}) {
        int a = pct * 255 / 100;
        auto &it = m->addAction(std::to_string(pct) + "%", [res, a](Server &s, CmdContext &) {
            setAndApply(s, res, std::to_string(a));
        });
        it.selected = [&s, res, a] { return std::abs(s.config.scrInt(res, 255) - a) < 3; };
        it.closeOnActivate = false;
    }
    return m;
}

// [applications] (label): the installed programs by category, from their
// desktop entries (fluxbox-wayland only, X11 fluxbox skips the tag). Read
// again when it is opened after an applications directory changed (a
// program installed or removed) or the icon theme did.
struct AppMenuCache {
    bool loaded = false;
    std::string signature, theme;
    std::vector<DesktopApp> apps;
    std::vector<std::string> iconFiles; // apps[i]'s icon file, "" without
    std::map<std::string, std::string> categoryIcons;
    std::string folderIcon;
};

AppMenuCache &appMenuCache() {
    static AppMenuCache c;
    return c;
}

// Icon= is a name, an absolute file, or (wrongly) a name with an extension
std::string appIconFile(const std::string &icon, const std::string &theme) {
    if (icon.empty())
        return {};
    if (icon[0] == '/')
        return fileExists(icon) ? icon : std::string();
    std::string name = icon;
    for (const char *e : {".png", ".svg", ".xpm"}) {
        size_t n = strlen(e);
        if (name.size() > n && toLower(name.substr(name.size() - n)) == e) {
            name.resize(name.size() - n);
            break;
        }
    }
    return findIcon(name, 48, 1, theme);
}

const char *categoryIconName(const std::string &key) {
    static const std::map<std::string, const char *> icons = {
        {"AudioVideo", "applications-multimedia"}, {"Development", "applications-development"},
        {"Education", "applications-education"},   {"Game", "applications-games"},
        {"Graphics", "applications-graphics"},     {"Network", "applications-internet"},
        {"Office", "applications-office"},         {"Science", "applications-science"},
        {"Settings", "preferences-desktop"},       {"System", "applications-system"},
        {"Utility", "applications-utilities"},     {"Wine", "wine"},
        {"", "applications-other"},
    };
    auto it = icons.find(key);
    return it == icons.end() ? "applications-other" : it->second;
}

// the category submenus, added to `menu` (its own or, {inline}, the one
// the tag is in)
void addApplicationGroups(Menu &menu) {
    Server &s = menu.server;
    AppMenuCache &c = appMenuCache();
    std::vector<std::string> dirs = applicationDirs();
    std::string sig = applicationsSignature(dirs);
    const std::string &theme = s.iconTheme();
    if (!c.loaded || sig != c.signature || theme != c.theme) {
        c.loaded = true;
        c.signature = sig;
        c.theme = theme;
        c.apps = cachedApplications(dirs, currentDesktopEnv());
        c.iconFiles.clear();
        for (const DesktopApp &a : c.apps)
            c.iconFiles.push_back(appIconFile(a.icon, theme));
        c.categoryIcons.clear();
        for (const auto &[key, label] : appCategories())
            c.categoryIcons[key] = findIcon(categoryIconName(key), 48, 1, theme);
        c.categoryIcons[""] = findIcon(categoryIconName(""), 48, 1, theme);
        c.folderIcon = findIcon("folder", 48, 1, theme);
        wlr_log(WLR_INFO, "applications menu: %zu programs", c.apps.size());
    }
    std::map<std::string, std::vector<size_t>> groups;
    for (size_t i = 0; i < c.apps.size(); ++i)
        groups[c.apps[i].category].push_back(i);
    // a category's programs; Wine's in their folders (folders first)
    struct Folder {
        std::map<std::string, std::unique_ptr<Folder>> sub;
        std::vector<size_t> apps;
    };
    std::function<void(Menu &, const Folder &)> fill = [&](Menu &into, const Folder &f) {
        for (const auto &[name, child] : f.sub) {
            auto sm = std::make_unique<Menu>(s, name);
            fill(*sm, *child);
            into.addSubmenu(name, std::move(sm), c.folderIcon);
        }
        for (size_t i : f.apps) {
            std::string cmd = c.apps[i].command;
            auto &item = into.addAction(c.apps[i].name, [cmd](Server &srv, CmdContext &) { srv.spawn(cmd); });
            item.icon = c.iconFiles[i];
        }
    };
    auto addGroup = [&](const std::string &key, const std::string &label) {
        auto it = groups.find(key);
        if (it == groups.end())
            return;
        Folder root;
        for (size_t i : it->second) {
            Folder *f = &root;
            for (const std::string &name : c.apps[i].folders) {
                auto &child = f->sub[name];
                if (!child)
                    child = std::make_unique<Folder>();
                f = child.get();
            }
            f->apps.push_back(i);
        }
        auto sub = std::make_unique<Menu>(s, label);
        fill(*sub, root);
        menu.addSubmenu(label, std::move(sub), c.categoryIcons[key]);
    };
    for (const auto &[key, label] : appCategories())
        addGroup(key, label);
    addGroup("", "Other");
}

void populateApplications(Menu &menu) {
    addApplicationGroups(menu);
    if (menu.items.empty())
        menu.addNop("(none)");
}

std::unique_ptr<Menu> applicationsMenu(Server &s, const std::string &title) {
    auto m = std::make_unique<Menu>(s, title);
    m->populate = populateApplications;
    return m;
}

// Wayland only: the monitors' scale, saved in init-wayland (X11 fluxbox has
// Xft.dpi). In Configuration, and anywhere with [scale] (label).
// The Scale menu of a monitor (`output`; "": the one under the pointer when
// it opens): ticked what it has (Automatic when its scale is automatic);
// a choice goes to its own setting when it has one
// (session.screen0.output.<name>.scale), else to session.screen0.scale.
std::unique_ptr<Menu> scaleMenu(Server &s, const std::string &title, const std::string &output) {
    auto m = std::make_unique<Menu>(s, title);
    m->populate = [output](Menu &menu) {
        Server &s = menu.server;
        std::string name = output;
        if (name.empty()) {
            Output *o = s.cursorOutput();
            if (!o && !s.outputs.empty())
                o = s.outputs.front();
            name = o ? o->name() : "";
        }
        auto isAuto = [&s, name] {
            std::string own = trim(s.outputSetting(name, "scale"));
            double g;
            return own.empty() ? !s.scaleSetting(g) : iequals(own, "auto");
        };
        auto &autoItem = menu.addAction("Automatic", [name](Server &s, CmdContext &) {
            s.setOutputScaleSetting(name, "auto");
        });
        autoItem.selected = isAuto;
        autoItem.closeOnActivate = false;
        for (int pct : {100, 125, 150, 175, 200, 250, 300}) {
            double v = pct / 100.0;
            char buf[16];
            snprintf(buf, sizeof buf, "%g", v);
            std::string value = buf;
            auto &it = menu.addAction(std::to_string(pct) + "%", [name, value](Server &s, CmdContext &) {
                s.setOutputScaleSetting(name, value);
            });
            it.selected = [&s, name, v, isAuto] {
                Output *o = s.outputByName(name);
                return o && !isAuto() && std::abs(o->wlr->scale - v) < 0.01;
            };
            it.closeOnActivate = false;
        }
    };
    return m;
}

// Wayland only: a monitor's adaptive sync (VRR), saved in init-wayland as
// session.screen0.output.<name>.adaptiveSync; applied at once.
std::unique_ptr<Menu> adaptiveSyncMenu(Server &s, const std::string &output) {
    auto m = std::make_unique<Menu>(s, "Adaptive sync");
    m->populate = [output](Menu &menu) {
        Server &s = menu.server;
        const std::pair<const char *, AdaptiveSyncMode> choices[] = {
            {"Off", AdaptiveSyncMode::Off},
            {"On", AdaptiveSyncMode::On},
            {"Fullscreen only", AdaptiveSyncMode::Fullscreen},
            {"Fullscreen games", AdaptiveSyncMode::Auto},
        };
        for (const auto &[label, mode] : choices) {
            auto &it = menu.addAction(label, [output, mode](Server &s, CmdContext &) {
                s.setAdaptiveSyncSetting(output, mode);
            });
            it.selected = [&s, output, mode] { return s.adaptiveSyncMode(output) == mode; };
            it.closeOnActivate = false;
        }
    };
    return m;
}

// Wayland only: a monitor's HDR, saved in init-wayland as
// session.screen0.output.<name>.hdr; applied at once. A monitor or renderer
// that cannot: said instead.
static void addHdrItem(Server &s, Menu &menu, const std::string &output) {
    Output *o = s.outputByName(output);
    HdrPlan p = o ? o->hdrPlanFor(true) : HdrPlan{false, HdrBlocker::Monitor};
    if (!p.on) {
        menu.addNop(std::string("HDR: ") + hdrBlockerText(p.blocker));
        return;
    }
    auto &it = menu.addAction("HDR", [output](Server &s, CmdContext &) { s.setHdrSetting(output, !s.hdrWanted(output)); });
    it.selected = [&s, output] { return s.hdrWanted(output); };
    it.closeOnActivate = false;
}

// Wayland only: the renderer, saved in init-wayland as session.renderer.
// It cannot be changed in a running session: it applies at the next login
// (or Restart, which closes the windows).
std::unique_ptr<Menu> rendererMenu(Server &s) {
    auto m = std::make_unique<Menu>(s, "Renderer");
    m->populate = [](Menu &menu) {
        Server &s = menu.server;
        std::string running = s.rendererName == "pixman" ? "Software" : s.rendererName == "vulkan" ? "Vulkan" : "GLES2";
        menu.addNop("Running: " + running);
        if (const char *env = getenv("WLR_RENDERER"); env && *env)
            menu.addNop(std::string("WLR_RENDERER=") + env + " decides");
        menu.addSeparator();
        for (auto [label, value] : {std::pair{"Automatic (GLES2)", "auto"}, std::pair{"Vulkan (experimental)", "vulkan"},
                                    std::pair{"Software", "pixman"}}) {
            std::string v = value;
            auto &it = menu.addAction(label, [v](Server &s, CmdContext &) {
                if (!s.config.setWayland("session.renderer", v))
                    wlr_log(WLR_ERROR, "could not write %s", s.config.waylandPath().c_str());
            });
            it.selected = [&s, v] {
                std::string c = s.configuredRendererSetting();
                return c == v || (v == "auto" && c == "gles2");
            };
            it.closeOnActivate = false;
        }
        menu.addSeparator();
        menu.addNop("Applies at the next login");
    };
    return m;
}

// The resolutions of a monitor, and the refresh rates of its current one.
// A choice is tried (Server::tryOutputMode): kept and saved only when
// confirmed, else back after 15 s.
std::unique_ptr<Menu> resolutionMenu(Server &s, const std::string &output) {
    auto m = std::make_unique<Menu>(s, "Resolution");
    m->populate = [output](Menu &menu) {
        Server &s = menu.server;
        Output *o = s.outputByName(output);
        std::vector<ModeInfo> modes = o ? o->modeInfos() : std::vector<ModeInfo>{};
        std::vector<std::pair<int, int>> sizes;
        for (const ModeInfo &mi : modes)
            if (std::find(sizes.begin(), sizes.end(), std::pair{mi.width, mi.height}) == sizes.end())
                sizes.emplace_back(mi.width, mi.height);
        std::sort(sizes.begin(), sizes.end(), [](auto a, auto b) {
            return long(a.first) * a.second != long(b.first) * b.second ? long(a.first) * a.second > long(b.first) * b.second
                                                                        : a.first > b.first;
        });
        for (auto [w, h] : sizes) {
            bool preferred = false;
            for (const ModeInfo &mi : modes)
                preferred |= mi.width == w && mi.height == h && mi.preferred;
            std::string label = std::to_string(w) + "x" + std::to_string(h) + (preferred ? " (native)" : "");
            int ww = w, hh = h;
            auto &it = menu.addAction(label, [output, ww, hh](Server &s, CmdContext &) {
                Output *o = s.outputByName(output);
                if (!o)
                    return;
                std::vector<ModeInfo> infos = o->modeInfos();
                int idx = findMode(infos, {ww, hh, 0}); // its highest refresh rate
                if (idx >= 0)
                    s.tryOutputMode(o, infos[idx]);
            });
            it.selected = [&s, output, ww, hh] {
                Output *o = s.outputByName(output);
                return o && o->currentMode().width == ww && o->currentMode().height == hh;
            };
        }
        if (menu.items.empty())
            menu.addNop("(no modes)");
    };
    return m;
}

std::unique_ptr<Menu> refreshMenu(Server &s, const std::string &output) {
    auto m = std::make_unique<Menu>(s, "Refresh rate");
    m->populate = [output](Menu &menu) {
        Server &s = menu.server;
        Output *o = s.outputByName(output);
        if (!o) {
            menu.addNop("(no modes)");
            return;
        }
        ModeInfo cur = o->currentMode();
        std::vector<ModeInfo> modes;
        for (const ModeInfo &mi : o->modeInfos())
            if (mi.width == cur.width && mi.height == cur.height)
                modes.push_back(mi);
        std::sort(modes.begin(), modes.end(), [](const ModeInfo &a, const ModeInfo &b) { return a.refresh > b.refresh; });
        for (const ModeInfo &mi : modes) {
            ModeInfo want = mi;
            auto &it = menu.addAction(refreshLabel(mi.refresh), [output, want](Server &s, CmdContext &) {
                s.tryOutputMode(s.outputByName(output), want);
            });
            it.selected = [&s, output, want] {
                Output *o = s.outputByName(output);
                return o && std::abs(o->currentMode().refresh - want.refresh) <= 1 &&
                       o->currentMode().width == want.width && o->currentMode().height == want.height;
            };
        }
        if (menu.items.empty())
            menu.addNop("(no modes)");
    };
    return m;
}

// Display > Screen off: OLED burn-in protection (ScreenIdle). Saved in
// init-wayland as session.screen0.screenOff / screenOffFullscreen.
std::unique_ptr<Menu> screenOffMenu(Server &s) {
    auto m = std::make_unique<Menu>(s, "Screen off");
    m->populate = [](Menu &menu) {
        Server &s = menu.server;
        auto choice = [&](const std::string &label, const char *res, const std::string &value, int64_t ms) {
            std::string key = std::string("session.screen0.") + res, v = value;
            auto &it = menu.addAction(label, [key, v](Server &s, CmdContext &) {
                if (!s.config.setWayland(key, v))
                    wlr_log(WLR_ERROR, "could not write %s", s.config.waylandPath().c_str());
                if (s.screenIdle)
                    s.screenIdle->reconfigure();
            });
            bool fs = std::string(res) == "screenOffFullscreen";
            it.selected = [&s, ms, fs] {
                if (!s.screenIdle)
                    return false;
                return (fs ? s.screenIdle->settings().fullscreenMs : s.screenIdle->settings().timeoutMs) == ms;
            };
            it.closeOnActivate = false;
        };
        for (int min : {5, 10, 15, 30, 60})
            choice("After " + std::to_string(min) + " minutes", "screenOff", std::to_string(min), min * 60000LL);
        choice("Never", "screenOff", "0", 0);
        menu.addSeparator();
        menu.addNop("A fullscreen window keeps it on:");
        choice("  No", "screenOffFullscreen", "0", 0);
        for (int h : {1, 2, 3, 4})
            choice("  Up to " + std::to_string(h) + (h == 1 ? " hour" : " hours"), "screenOffFullscreen",
                   std::to_string(h * 60), h * 3600000LL);
        choice("  Always", "screenOffFullscreen", "always", -1);
        menu.addSeparator();
        menu.addCommand("Off now", "ScreenOff");
    };
    return m;
}

// Configuration > Lock screen: lock after a time without input, before the
// system sleeps, now. Saved in init-wayland (session.screen0.lockAfter,
// session.lockBeforeSleep); the lock screen is session.lockCommand.
std::unique_ptr<Menu> lockMenu(Server &s) {
    auto m = std::make_unique<Menu>(s, "Lock screen");
    m->populate = [](Menu &menu) {
        Server &s = menu.server;
        auto save = [](Server &s, const std::string &key, const std::string &v) {
            if (!s.config.setWayland(key, v))
                wlr_log(WLR_ERROR, "could not write %s", s.config.waylandPath().c_str());
            if (s.screenIdle)
                s.screenIdle->reconfigure();
            if (s.logind)
                s.logind->reconfigure();
        };
        auto after = [&](const std::string &label, int min) {
            auto &it = menu.addAction(label, [save, min](Server &s, CmdContext &) {
                save(s, "session.screen0.lockAfter", std::to_string(min));
            });
            it.selected = [&s, min] { return parseIdleMinutes(s.config.scr("lockAfter"), 0, false) == min * 60000LL; };
            it.closeOnActivate = false;
        };
        for (int min : {5, 10, 15, 30})
            after("After " + std::to_string(min) + " minutes", min);
        after("Never", 0);
        menu.addSeparator();
        auto &sleep = menu.addAction("Lock before sleep", [save](Server &s, CmdContext &) {
            bool on = toLower(trim(s.config.str("session.lockBeforeSleep", "true"))) != "false";
            save(s, "session.lockBeforeSleep", on ? "false" : "true");
        });
        sleep.selected = [&s] { return toLower(trim(s.config.str("session.lockBeforeSleep", "true"))) != "false"; };
        sleep.closeOnActivate = false;
        menu.addSeparator();
        menu.addCommand("Lock now", "LockScreen");
    };
    return m;
}

// Configuration > Display: the monitors and graphics (Wayland only, saved in
// init-wayland). With several monitors their modes are in a submenu each.
std::unique_ptr<Menu> displayMenu(Server &s) {
    auto m = std::make_unique<Menu>(s, "Display");
    m->populate = [](Menu &menu) {
        Server &s = menu.server;
        if (s.outputs.size() == 1) {
            std::string name = s.outputs.front()->name();
            menu.addSubmenu("Resolution", resolutionMenu(s, name));
            menu.addSubmenu("Refresh rate", refreshMenu(s, name));
            menu.addSubmenu("Scale", scaleMenu(s, "Scale", name));
            menu.addSubmenu("Adaptive sync", adaptiveSyncMenu(s, name));
            addHdrItem(s, menu, name);
        } else {
            // a submenu each, its scale too
            for (Output *o : s.outputs) {
                auto sub = std::make_unique<Menu>(s, o->name());
                sub->addSubmenu("Resolution", resolutionMenu(s, o->name()));
                sub->addSubmenu("Refresh rate", refreshMenu(s, o->name()));
                sub->addSubmenu("Scale", scaleMenu(s, "Scale", o->name()));
                sub->addSubmenu("Adaptive sync", adaptiveSyncMenu(s, o->name()));
                addHdrItem(s, *sub, o->name());
                menu.addSubmenu(o->name(), std::move(sub));
            }
        }
        menu.addSubmenu("Screen off", screenOffMenu(s));
        // games asking for vsync off (tearing-control-v1) in fullscreen
        auto &tearing = menu.addAction("Allow tearing", [](Server &s, CmdContext &) {
            if (!s.config.setWayland("session.screen0.allowTearing", s.allowTearing ? "false" : "true"))
                wlr_log(WLR_ERROR, "could not write %s", s.config.waylandPath().c_str());
            s.allowTearing = !s.allowTearing;
        });
        tearing.selected = [&s] { return s.allowTearing; };
        tearing.closeOnActivate = false;
        menu.addSubmenu("Renderer", rendererMenu(s));
    };
    return m;
}

// The slit's menu (right click on the slit, Configuration > Slit), like
// fluxbox': placement, layer, auto hide, maximize over, alpha, and the order
// of the dock apps (saved in the slitlist file).
std::unique_ptr<Menu> slitMenu(Server &s) {
    auto m = std::make_unique<Menu>(s, "Slit");
    m->populate = [](Menu &menu) {
        Server &s = menu.server;
        auto place = std::make_unique<Menu>(s, "Placement");
        for (auto [label, value] : {std::pair{"Top Left", "TopLeft"}, std::pair{"Top Center", "TopCenter"},
                                    std::pair{"Top Right", "TopRight"}, std::pair{"Left Top", "LeftTop"},
                                    std::pair{"Left Center", "LeftCenter"}, std::pair{"Left Bottom", "LeftBottom"},
                                    std::pair{"Right Top", "RightTop"}, std::pair{"Right Center", "RightCenter"},
                                    std::pair{"Right Bottom", "RightBottom"}, std::pair{"Bottom Left", "BottomLeft"},
                                    std::pair{"Bottom Center", "BottomCenter"},
                                    std::pair{"Bottom Right", "BottomRight"}})
            addChoice(*place, label, "slit.placement", value, "RightBottom");
        menu.addSubmenu("Placement", std::move(place));
        auto layer = std::make_unique<Menu>(s, "Layer");
        for (Layer l : {Layer::AboveDock, Layer::Dock, Layer::Top, Layer::Normal, Layer::Bottom, Layer::Desktop})
            addChoice(*layer, layerName(l), "slit.layer", layerName(l), "Dock");
        menu.addSubmenu("Layer", std::move(layer));
        if (s.outputs.size() > 1)
            menu.addSubmenu("On Head", onHeadMenu(s, "Slit on Head", "slit.onhead", 0));
        addToggle(menu, "Auto hide", "slit.autoHide", false);
        addToggle(menu, "Auto raise", "slit.autoRaise", false);
        addToggle(menu, "Maximize Over", "slit.maxOver", false);
        menu.addSubmenu("Alpha", alphaMenu(s, "Alpha", "slit.alpha"));
        if (s.slit && s.slit->clients().size() > 1) {
            auto order = std::make_unique<Menu>(s, "Clients");
            for (Client *c : s.slit->clients()) {
                std::string name = c->instanceName().empty() ? c->appId() : c->instanceName();
                auto one = std::make_unique<Menu>(s, name);
                for (auto [label, dir] : {std::pair{"Cycle Up", -1}, std::pair{"Cycle Down", 1}})
                    one->addAction(label, [c, dir = dir](Server &s, CmdContext &) {
                        if (s.slit && s.slit->has(c))
                            s.slit->cycle(c, dir);
                    }).closeOnActivate = false;
                order->addSubmenu(name, std::move(one));
            }
            menu.addSubmenu("Clients", std::move(order));
        }
    };
    return m;
}

// Configuration > Toolbar > Dim when idle (OLED): saved in init-wayland as
// session.screen0.toolbar.dimAfter (seconds) and toolbar.dimLevel (%).
std::unique_ptr<Menu> toolbarDimMenu(Server &s) {
    auto m = std::make_unique<Menu>(s, "Dim when idle");
    m->populate = [](Menu &menu) {
        Server &s = menu.server;
        auto choice = [&](const std::string &label, const char *res, const std::string &value, bool level) {
            std::string key = std::string("session.screen0.toolbar.") + res, v = value;
            auto &it = menu.addAction(label, [key, v](Server &s, CmdContext &) {
                if (!s.config.setWayland(key, v))
                    wlr_log(WLR_ERROR, "could not write %s", s.config.waylandPath().c_str());
                if (s.toolbar)
                    s.toolbar->reconfigure();
            });
            it.selected = [&s, v, level] {
                if (level)
                    return std::abs(parseDimLevel(s.config.scr("toolbar.dimLevel", "25"), 0.25) -
                                    parseDimLevel(v, -1)) < 0.001;
                return parseDimAfter(s.config.scr("toolbar.dimAfter", "0")) == parseDimAfter(v);
            };
            it.closeOnActivate = false;
        };
        choice("Never", "dimAfter", "0", false);
        for (int sec : {5, 10, 30})
            choice("After " + std::to_string(sec) + " seconds", "dimAfter", std::to_string(sec), false);
        choice("After 1 minute", "dimAfter", "60", false);
        menu.addSeparator();
        menu.addNop("Brightness when dimmed:");
        choice("  Black", "dimLevel", "0", true);
        for (int pct : {10, 25, 50})
            choice("  " + std::to_string(pct) + "%", "dimLevel", std::to_string(pct), true);
    };
    return m;
}

// The toolbar's Iconbar submenu, like fluxbox': its modes (the pattern of
// iconbar.mode; the {static} {groups} options kept), alignment, pictures.
std::unique_ptr<Menu> iconbarMenu(Server &s) {
    auto m = std::make_unique<Menu>(s, "Iconbar");
    m->populate = [](Menu &menu) {
        Server &s = menu.server;
        const std::string def = "{static groups} (workspace)";
        auto mode = [&s, def] { return s.config.scr("iconbar.mode", def); };
        for (auto [label, pattern] : {std::pair{"None", "none"}, std::pair{"Icons", "(minimized=yes)"},
                                      std::pair{"No Icons", "(minimized=no)"},
                                      std::pair{"Workspace Icons", "(minimized=yes) (workspace)"},
                                      std::pair{"Workspace No Icons", "(minimized=no) (workspace)"},
                                      std::pair{"Workspace", "(workspace)"}, std::pair{"All Windows", ""}}) {
            std::string p = pattern;
            auto &it = menu.addAction(label, [mode, p](Server &s, CmdContext &) {
                setAndApply(s, "iconbar.mode", iconbarWithPattern(mode(), p));
            });
            it.selected = [mode, p] { return iconbarPattern(mode()) == iconbarPattern(p); };
            it.closeOnActivate = false;
        }
        menu.addSeparator();
        // fluxbox-wayland: the {static} and {groups} options (#32)
        for (auto [label, option] : {std::pair{"Fixed Order", "static"}, std::pair{"One Button per Window", "groups"}}) {
            std::string o = option;
            auto &it = menu.addAction(label, [mode, o](Server &s, CmdContext &) {
                std::string m = mode();
                setAndApply(s, "iconbar.mode", iconbarWithOption(m, o, !iconbarOption(m, o)));
            });
            it.selected = [mode, o] { return iconbarOption(mode(), o); };
            it.closeOnActivate = false;
        }
        menu.addSeparator();
        auto align = std::make_unique<Menu>(s, "Alignment");
        for (auto [label, value] : {std::pair{"Left", "Left"}, std::pair{"Relative", "Relative"},
                                    std::pair{"Relative (Smart)", "RelativeSmart"}, std::pair{"Right", "Right"}})
            addChoice(*align, label, "iconbar.alignment", value, "Relative");
        menu.addSubmenu("Alignment", std::move(align));
        addToggle(menu, "Show Pictures", "iconbar.usePixmap", true);
    };
    return m;
}

// The toolbar's Clock submenu, like fluxbox' ClockTool menu.
std::unique_ptr<Menu> clockMenu(Server &s) {
    auto m = std::make_unique<Menu>(s, "Clock");
    m->populate = [](Menu &menu) {
        Server &s = menu.server;
        auto fmt = [&s] { return s.config.scr("strftimeFormat", "%k:%M"); };
        auto &h24 = menu.addAction("Clock: 24h", [fmt](Server &s, CmdContext &) {
            setAndApply(s, "strftimeFormat", clock24h(fmt()));
        });
        h24.selected = [fmt] { return !clockIs12h(fmt()); };
        h24.closeOnActivate = false;
        auto &h12 = menu.addAction("Clock: 12h", [fmt](Server &s, CmdContext &) {
            setAndApply(s, "strftimeFormat", clock12h(fmt()));
        });
        h12.selected = [fmt] { return clockIs12h(fmt()); };
        h12.closeOnActivate = false;
        menu.addAction("Edit Clock Format", [](Server &s, CmdContext &) { openClockFormatDialog(s); });
    };
    return m;
}

// The toolbar's menu (right click on the toolbar, Configuration > Toolbar),
// like fluxbox': visible, auto hide, auto raise, width, maximize over, layer,
// placement, alpha, ours dim when idle, and the iconbar's and the clock's.
// The toolbar's tools (toolbar.tools): ticked the ones it has; a click adds
// or removes one, the others keep their order.
std::unique_ptr<Menu> toolbarToolsMenu(Server &s) {
    auto m = std::make_unique<Menu>(s, "Tools");
    m->populate = [](Menu &menu) {
        Server &s = menu.server;
        static const std::pair<const char *, const char *> labels[] = {
            {"prevworkspace", "Previous workspace"}, {"workspacename", "Workspace name"},
            {"nextworkspace", "Next workspace"},     {"iconbar", "Iconbar"},
            {"systemtray", "System tray"},           {"prevwindow", "Previous window"},
            {"nextwindow", "Next window"},           {"keyboardlayout", "Keyboard layout"},
            {"volume", "Volume"},                    {"fps", "FPS"},
            {"clock", "Clock"},
        };
        for (const auto &[tool, label] : labels) {
            std::string t = tool;
            auto &it = menu.addAction(label, [t](Server &s, CmdContext &) {
                std::string tools = s.config.scr("toolbar.tools", kDefaultToolbarTools);
                setAndApply(s, "toolbar.tools", toolsWith(tools, t, !toolsHas(tools, t)));
            });
            it.selected = [&s, t] { return toolsHas(s.config.scr("toolbar.tools", kDefaultToolbarTools), t); };
            it.closeOnActivate = false;
        }
    };
    return m;
}

std::unique_ptr<Menu> toolbarMenu(Server &s) {
    auto m = std::make_unique<Menu>(s, "Toolbar");
    m->populate = [](Menu &menu) {
        Server &s = menu.server;
        addToggle(menu, "Visible", "toolbar.visible", true);
        addToggle(menu, "Auto hide", "toolbar.autoHide", false);
        addToggle(menu, "Auto raise", "toolbar.autoRaise", false);
        // numbers like fluxbox' IntMenuItem: the wheel over them (or
        // Left/Right) changes them, the toolbar at once
        auto setInt = [](const char *res) {
            std::string r = res;
            return [r](Server &s, int v) { setAndApply(s, r, std::to_string(v)); };
        };
        menu.addInt("Width Percent", 10, 100, 1, [&s] { return s.config.scrInt("toolbar.widthPercent", 100); },
                    setInt("toolbar.widthPercent"));
        // fluxbox-wayland: toolbar.height (fluxbox only reads it from init);
        // 0 is the style's height, shown as what it is (the wheel goes on from there)
        menu.addInt("Height", 10, 99, 1, [&s] {
            int h = s.config.scrInt("toolbar.height", 0);
            return h > 0 && h < 100 ? h : s.toolbar ? s.toolbar->styleHeight() : 0;
        }, setInt("toolbar.height"));
        auto &styleH = menu.addAction("Height from the style", [](Server &s, CmdContext &) {
            setAndApply(s, "toolbar.height", "0");
        });
        styleH.selected = [&s] {
            int h = s.config.scrInt("toolbar.height", 0);
            return !(h > 0 && h < 100);
        };
        styleH.closeOnActivate = false;
        addToggle(menu, "Maximize Over", "toolbar.maxOver", false);
        auto layer = std::make_unique<Menu>(s, "Layer");
        for (Layer l : {Layer::AboveDock, Layer::Dock, Layer::Top, Layer::Normal, Layer::Bottom, Layer::Desktop})
            addChoice(*layer, layerName(l), "toolbar.layer", layerName(l), "Dock");
        menu.addSubmenu("Layer", std::move(layer));
        if (s.outputs.size() > 1)
            menu.addSubmenu("On Head", onHeadMenu(s, "Toolbar on Head", "toolbar.onhead", 1));
        // fluxbox' twelve, as in the slit's menu
        auto place = std::make_unique<Menu>(s, "Placement");
        for (auto [label, value] : {std::pair{"Top Left", "TopLeft"}, std::pair{"Top Center", "TopCenter"},
                                    std::pair{"Top Right", "TopRight"}, std::pair{"Left Top", "LeftTop"},
                                    std::pair{"Left Center", "LeftCenter"}, std::pair{"Left Bottom", "LeftBottom"},
                                    std::pair{"Right Top", "RightTop"}, std::pair{"Right Center", "RightCenter"},
                                    std::pair{"Right Bottom", "RightBottom"}, std::pair{"Bottom Left", "BottomLeft"},
                                    std::pair{"Bottom Center", "BottomCenter"},
                                    std::pair{"Bottom Right", "BottomRight"}})
            addChoice(*place, label, "toolbar.placement", value, "BottomCenter");
        menu.addSubmenu("Placement", std::move(place));
        menu.addInt("Alpha", 0, 255, 5, [&s] { return s.config.scrInt("toolbar.alpha", 255); },
                    setInt("toolbar.alpha"));
        menu.addSubmenu("Dim when idle", toolbarDimMenu(s));
        menu.addSeparator();
        menu.addSubmenu("Tools", toolbarToolsMenu(s));
        menu.addSubmenu("Iconbar", iconbarMenu(s));
        menu.addSubmenu("Clock", clockMenu(s));
    };
    return m;
}

// Configuration > Round Corners: the style's round corners, written to the
// style overlay (its keys win over the style's, so they stay with another
// style): which window and menu corners, the toolbar's and the slit's, and
// each one's radius. The style is read again at once; the menu stays open.
std::unique_ptr<Menu> roundCornersMenu(Server &s) {
    auto m = std::make_unique<Menu>(s, "Round Corners");
    m->populate = [](Menu &menu) {
        Server &s = menu.server;
        auto write = [](Server &s, const std::string &key, const std::string &value) {
            std::string path = s.config.styleOverlay();
            if (!setFileResource(path, key, value, "! ~/.fluxbox/overlay: style keys that win over the style's"))
                wlr_log(WLR_ERROR, "could not write %s", path.c_str());
            s.reloadStyle();
        };
        // a corner each, on or off: the style's corners (the overlay's in it)
        auto corners = [&](const char *title, const char *key, std::function<unsigned()> get) {
            auto sub = std::make_unique<Menu>(s, title);
            for (auto [label, bit] : {std::pair{"Top Left", CornerTopLeft}, std::pair{"Top Right", CornerTopRight},
                                      std::pair{"Bottom Left", CornerBottomLeft},
                                      std::pair{"Bottom Right", CornerBottomRight}}) {
                auto &it = sub->addAction(label, [write, key = std::string(key), get, bit = bit](Server &s, CmdContext &) {
                    write(s, key, cornersName(get() ^ bit));
                });
                it.selected = [get, bit = bit] { return (get() & bit) != 0; };
                it.closeOnActivate = false;
            }
            menu.addSubmenu(title, std::move(sub));
        };
        auto radius = [&](const char *label, const char *key, std::function<int()> get) {
            menu.addInt(label, 0, 50, 1, get, [write, key = std::string(key)](Server &s, int v) {
                write(s, key, std::to_string(v));
            });
        };
        auto shaped = [&](const char *label, const char *key, std::function<bool()> get) {
            auto &it = menu.addAction(label, [write, key = std::string(key), get](Server &s, CmdContext &) {
                write(s, key, get() ? "false" : "true");
            });
            it.selected = get;
            it.closeOnActivate = false;
        };
        corners("Windows", "window.roundCorners", [&s] { return s.theme.window.corners; });
        radius("Window Radius", "window.roundCorners.radius", [&s] { return s.theme.window.cornerRadius; });
        corners("Menus", "menu.roundCorners", [&s] { return s.theme.menu.corners; });
        radius("Menu Radius", "menu.roundCorners.radius", [&s] { return s.theme.menu.cornerRadius; });
        menu.addSeparator();
        // the toolbar: its corners (toolbar.roundCorners; as they are now,
        // also shaped's), or fluxbox' shaped
        {
            auto sub = std::make_unique<Menu>(s, "Toolbar");
            auto now = [&s] { return s.toolbar ? s.toolbar->roundCorners() : 0u; };
            for (auto [label, bit] : {std::pair{"Top Left", CornerTopLeft}, std::pair{"Top Right", CornerTopRight},
                                      std::pair{"Bottom Left", CornerBottomLeft},
                                      std::pair{"Bottom Right", CornerBottomRight}}) {
                auto &it = sub->addAction(label, [write, now, bit = bit](Server &s, CmdContext &) {
                    write(s, "toolbar.roundCorners", cornersName(now() ^ bit));
                });
                it.selected = [now, bit = bit] { return (now() & bit) != 0; };
                it.closeOnActivate = false;
            }
            sub->addSeparator();
            // fluxbox' own: the corners away from the screen's edges (the
            // corners of toolbar.roundCorners go)
            auto &sh = sub->addAction("Shaped (away from the edges)", [write](Server &s, CmdContext &) {
                bool on = !s.theme.toolbar.shaped || s.theme.toolbar.cornersSet;
                std::string path = s.config.styleOverlay();
                removeFileResource(path, "toolbar.roundCorners");
                write(s, "toolbar.shaped", on ? "true" : "false");
            });
            sh.selected = [&s] { return s.theme.toolbar.shaped && !s.theme.toolbar.cornersSet; };
            sh.closeOnActivate = false;
            menu.addSubmenu("Toolbar", std::move(sub));
        }
        radius("Toolbar Radius", "toolbar.roundCorners.radius", [&s] { return s.theme.toolbar.cornerRadius; });
        shaped("Slit Corners", "slit.shaped", [&s] { return s.theme.slit.shaped; });
        radius("Slit Radius", "slit.shaped.radius", [&s] { return s.theme.slit.shapeRadius; });
    };
    return m;
}

std::unique_ptr<Menu> configMenu(Server &s, const std::string &title) {
    auto m = std::make_unique<Menu>(s, title.empty() ? "Configuration" : title);
    m->populate = [](Menu &menu) {
        Server &s = menu.server;
        auto focus = std::make_unique<Menu>(s, "Focus Model");
        addChoice(*focus, "Click To Focus", "focusModel", "ClickFocus", "ClickFocus");
        addChoice(*focus, "Mouse Focus", "focusModel", "MouseFocus", "ClickFocus");
        addChoice(*focus, "Strict Mouse Focus", "focusModel", "StrictMouseFocus", "ClickFocus");
        focus->addSeparator();
        addChoice(*focus, "Click Tab Focus", "tabFocusModel", "ClickToTabFocus", "ClickToTabFocus");
        addChoice(*focus, "Mouse Tab Focus", "tabFocusModel", "SloppyTabFocus", "ClickToTabFocus");
        focus->addSeparator();
        addToggle(*focus, "Focus New Windows", "focusNewWindows", true);
        addToggle(*focus, "Keep Head", "focusSameHead", false);
        addToggle(*focus, "Auto Raise", "autoRaise", true);
        addToggle(*focus, "Click Raises", "clickRaises", true);
        menu.addSubmenu("Focus Model", std::move(focus));

        auto max = std::make_unique<Menu>(s, "Maximize Options");
        addToggle(*max, "Full Maximization", "fullMaximization", false);
        addToggle(*max, "Ignore Resize Increment", "maxIgnoreIncrement", true);
        addToggle(*max, "Disable Moving", "maxDisableMove", false);
        addToggle(*max, "Disable Resizing", "maxDisableResize", false);
        menu.addSubmenu("Maximize Options", std::move(max));

        auto alpha = std::make_unique<Menu>(s, "Transparency");
        alpha->addSubmenu("Focused Window Alpha", alphaMenu(s, "Focused Window Alpha", "window.focus.alpha"));
        alpha->addSubmenu("Unfocused Window Alpha", alphaMenu(s, "Unfocused Window Alpha", "window.unfocus.alpha"));
        alpha->addSubmenu("Menu Alpha", alphaMenu(s, "Menu Alpha", "menu.alpha"));
        menu.addSubmenu("Transparency", std::move(alpha));
        menu.addSubmenu("Round Corners", roundCornersMenu(s));

        menu.addSubmenu("Display", displayMenu(s));
        menu.addSubmenu("Lock screen", lockMenu(s));

        auto placement = std::make_unique<Menu>(s, "Window Placement");
        for (auto [label, value] : {std::pair{"Row Smart Placement", "RowSmartPlacement"},
                                    std::pair{"Col Smart Placement", "ColSmartPlacement"},
                                    std::pair{"Row Min Overlap Placement", "RowMinOverlapPlacement"},
                                    std::pair{"Col Min Overlap Placement", "ColMinOverlapPlacement"},
                                    std::pair{"Cascade Placement", "CascadePlacement"},
                                    std::pair{"Under Mouse Placement", "UnderMousePlacement"}})
            addChoice(*placement, label, "windowPlacement", value, "RowSmartPlacement");
        menu.addSubmenu("Window Placement", std::move(placement));

        addToggle(menu, "Workspace Warping", "workspacewarping", true);

        menu.addSubmenu("Toolbar", toolbarMenu(s));
        if (s.slit)
            menu.addSubmenu("Slit", slitMenu(s));
        // after changing a file by hand: read everything again
        menu.addSeparator();
        menu.addCommand("Reconfigure", "Reconfigure");
    };
    return m;
}

void addEntries(Server &s, Menu &m, const std::vector<MenuEntry> &entries, bool window_menu);

// [applications] (label) {inline}: the categories directly in the menu the
// tag is in, not in a submenu of their own
bool isInlineApps(const MenuEntry &e) { return e.tag == "applications" && iequals(trim(e.command), "inline"); }

// A menu level from its entries. One with [applications] {inline} is built
// again each time it opens (a program installed or removed), like the
// Applications submenu; menus are closed before one opens, so none of its
// submenus is open then.
void fillLevel(Server &s, Menu &m, const std::vector<MenuEntry> &entries, bool wm) {
    addEntries(s, m, entries, wm);
    if (std::any_of(entries.begin(), entries.end(), isInlineApps))
        m.populate = [&s, entries, wm](Menu &mm) { addEntries(s, mm, entries, wm); };
}

// The window menu's Remember... (fluxbox' Remember menu): each attribute
// ticked when the window's entry in the apps file has it; choosing one
// remembers it with the window's value now, or forgets it. Forget: the
// whole entry out of the apps file.
std::unique_ptr<Menu> rememberMenu(Server &s) {
    auto m = std::make_unique<Menu>(s, "Remember...");
    m->populate = [](Menu &menu) {
        Server &s = menu.server;
        Menu *mm = &menu;
        auto client = [mm]() -> Client * { return mm->targetWindow ? mm->targetWindow->active() : nullptr; };
        for (const auto &[attr, label] : Remember::menuAttributes()) {
            if (attr == "head" && s.outputs.size() < 2)
                continue; // one monitor: nothing to choose
            std::string a = attr;
            auto &it = menu.addAction(label, [mm, a](Server &s, CmdContext &) {
                if (mm->targetWindow && s.remember)
                    s.remember->toggle(mm->targetWindow->active(), mm->targetWindow, a);
            });
            it.selected = [&s, client, a] { return s.remember && client() && s.remember->remembers(client(), a); };
            it.closeOnActivate = false;
        }
        menu.addSeparator();
        menu.addAction("Forget", [mm](Server &s, CmdContext &) {
            if (mm->targetWindow && s.remember)
                s.remember->forget(mm->targetWindow->active());
        });
    };
    return m;
}

std::unique_ptr<Menu> windowMenuSendTo(Server &s) {
    auto m = std::make_unique<Menu>(s, "Send To...");
    m->populate = [](Menu &menu) {
        Server &s = menu.server;
        for (int i = 0; i < s.workspaceCount; ++i) {
            auto &it = menu.addAction(s.workspaceName(i), [i](Server &s, CmdContext &ctx) {
                if (ctx.win)
                    s.sendToWorkspace(ctx.win, i, false);
            });
            Menu *mm = &menu;
            it.selected = [mm, i] { return mm->targetWindow && mm->targetWindow->workspace == i; };
        }
    };
    return m;
}

std::unique_ptr<Menu> windowMenuLayer(Server &s) {
    auto m = std::make_unique<Menu>(s, "Layer...");
    m->populate = [](Menu &menu) {
        for (Layer l : {Layer::AboveDock, Layer::Dock, Layer::Top, Layer::Normal, Layer::Bottom, Layer::Desktop}) {
            auto &it = menu.addAction(layerName(l), [l](Server &, CmdContext &ctx) {
                if (ctx.win)
                    ctx.win->setLayer(l);
            });
            Menu *mm = &menu;
            it.selected = [mm, l] { return mm->targetWindow && mm->targetWindow->layer == l; };
        }
    };
    return m;
}

std::unique_ptr<Menu> windowMenuAlpha(Server &s) {
    auto m = std::make_unique<Menu>(s, "Transparency");
    for (int pct : {100, 90, 80, 70, 60, 50}) {
        int a = pct * 255 / 100;
        m->addAction(std::to_string(pct) + "%", [a](Server &, CmdContext &ctx) {
            if (ctx.win) {
                ctx.win->setAlpha(a, a);
                ctx.win->customAlpha = true;
            }
        });
    }
    return m;
}

void addEntries(Server &s, Menu &m, const std::vector<MenuEntry> &entries, bool wm) {
    for (const MenuEntry &e : entries) {
        const std::string &t = e.tag;
        std::string label = e.label;
        auto win = [&](const std::string &def, const std::string &cmd, std::function<bool(Window *)> sel = {}) {
            auto &it = m.addCommand(label.empty() ? def : label, cmd, e.icon);
            if (sel) {
                Menu *mm = &m;
                it.selected = [mm, sel] { return mm->targetWindow && sel(mm->targetWindow); };
            }
        };
        if (t == "exec") {
            m.addCommand(label, "Exec " + e.command, e.icon);
        } else if (t == "command") {
            m.addCommand(label, e.command, e.icon);
        } else if (t == "nop") {
            m.addNop(label);
        } else if (t == "separator") {
            m.addSeparator();
        } else if (t == "submenu") {
            auto sub = std::make_unique<Menu>(s, e.title.empty() ? label : e.title);
            fillLevel(s, *sub, e.children, wm);
            m.addSubmenu(label, std::move(sub), e.icon);
        } else if (t == "exit") {
            m.addCommand(label.empty() ? "Exit" : label, "Exit", e.icon);
        } else if (t == "restart") {
            m.addCommand(label.empty() ? "Restart" : label, "Restart " + e.command, e.icon);
        } else if (t == "reconfig") {
            m.addCommand(label.empty() ? "Reload config" : label, "Reconfigure", e.icon);
        } else if (t == "style") {
            m.addCommand(label, "SetStyle " + e.command, e.icon).closeOnActivate = false;
        } else if (t == "stylesdir" || t == "stylesmenu" || t == "themesdir" || t == "themesmenu") {
            // [stylesdir] (dir)  or  [stylesmenu] {dir}, like fluxbox
            bool menu_form = t == "stylesmenu" || t == "themesmenu";
            addStyles(m, menu_form ? e.command : label);
        } else if (t == "wallpapers" || t == "wallpapermenu" || t == "rootcommands") {
            // [wallpapers] (dir) {command}
            addWallpapers(m, label, e.command);
        } else if (t == "applications" && isInlineApps(e)) {
            addApplicationGroups(m);
        } else if (t == "applications") {
            // fluxbox-wayland only (X11 fluxbox skips unknown tags)
            std::string l = label.empty() ? "Applications" : label;
            m.addSubmenu(l, applicationsMenu(s, e.title.empty() ? l : e.title), e.icon);
        } else if (t == "scale") {
            // fluxbox-wayland only (X11 fluxbox skips unknown tags)
            // the monitor under the pointer when it opens
            m.addSubmenu(label.empty() ? "Scale" : label, scaleMenu(s, label.empty() ? "Scale" : label, ""), e.icon);
        } else if (t == "workspaces") {
            m.addSubmenu(label.empty() ? "Workspaces" : label, buildWorkspaceMenu(s), e.icon);
        } else if (t == "config") {
            m.addSubmenu(label.empty() ? "Configuration" : label, configMenu(s, label), e.icon);
        } else if (t == "shade") {
            win("Shade", "Shade", [](Window *w) { return w->shaded; });
        } else if (t == "stick") {
            win("Stick", "Stick", [](Window *w) { return w->sticky; });
        } else if (t == "maximize") {
            win("Maximize", "Maximize", [](Window *w) { return w->isMaximized(); });
        } else if (t == "iconify" || t == "minimize") {
            win("Iconify", "Minimize");
        } else if (t == "raise") {
            win("Raise", "Raise");
        } else if (t == "lower") {
            win("Lower", "Lower");
        } else if (t == "close") {
            win("Close", "Close");
        } else if (t == "kill" || t == "killwindow") {
            win("Kill", "Kill");
        } else if (t == "settitledialog") {
            win("Set Title", "SetTitleDialog");
        } else if (t == "sendto") {
            m.addSubmenu(label.empty() ? "Send To..." : label, windowMenuSendTo(s));
        } else if (t == "layer") {
            m.addSubmenu(label.empty() ? "Layer..." : label, windowMenuLayer(s));
        } else if (t == "alpha") {
            m.addSubmenu(label.empty() ? "Transparency" : label, windowMenuAlpha(s));
        } else if (t == "extramenus") {
            // fluxbox' Remember... menu: what of the window the apps file keeps
            m.addSubmenu("Remember...", rememberMenu(s));
        } else if (t == "begin" || t == "end" || t == "encoding" || t == "endencoding") {
        } else {
            wlr_log(WLR_INFO, "menu: unsupported tag [%s]", t.c_str());
        }
    }
}

} // namespace

std::unique_ptr<Menu> buildSlitMenu(Server &s) { return slitMenu(s); }
std::unique_ptr<Menu> buildToolbarMenu(Server &s) { return toolbarMenu(s); }

// The volume tool's menu: the default output's volume as a number (the
// wheel, Left/Right, clicks), mute, the microphone's mute, the mixer
// (toolbar.volumeMixer).
namespace {

// the outputs or inputs: the default one ticked, choosing one makes it the
// default (programs that did not choose one of their own follow)
std::unique_ptr<Menu> audioDeviceMenu(Server &s, bool input) {
    auto m = std::make_unique<Menu>(s, input ? "Input" : "Output");
    m->populate = [input](Menu &menu) {
        Server &s = menu.server;
        const AudioSetup &a = s.audio->setup();
        const auto &list = input ? a.sources : a.sinks;
        if (list.empty())
            menu.addNop("None");
        for (const AudioDevice &d : list) {
            std::string name = d.name;
            auto &it = menu.addAction(d.description,
                                      [input, name](Server &s, CmdContext &) { s.audio->setDefault(input, name); });
            it.selected = [&s, input, name] {
                const AudioSetup &a = s.audio->setup();
                return (input ? a.defaultSource : a.defaultSink) == name;
            };
        }
    };
    return m;
}

// a program's stream: its volume, its mute, the output it plays on
std::unique_ptr<Menu> audioStreamMenu(Server &s, const std::string &title, uint32_t index) {
    auto m = std::make_unique<Menu>(s, title);
    m->populate = [index](Menu &menu) {
        Server &s = menu.server;
        menu.addInt("Volume", 0, 100, 5,
                    [&s, index] {
                        const AudioStream *st = s.audio->stream(index);
                        return st ? st->percent : 0;
                    },
                    [index](Server &s, int v) { s.audio->setStreamVolume(index, v); });
        auto &mute = menu.addAction("Mute", [index](Server &s, CmdContext &) { s.audio->toggleStreamMute(index); });
        mute.selected = [&s, index] {
            const AudioStream *st = s.audio->stream(index);
            return st && st->muted;
        };
        mute.closeOnActivate = false;
        const auto &sinks = s.audio->setup().sinks;
        if (sinks.size() < 2)
            return;
        menu.addSeparator();
        menu.addNop("Play on");
        for (const AudioDevice &d : sinks) {
            std::string name = d.name;
            uint32_t sink = d.index;
            auto &it = menu.addAction(d.description,
                                      [index, name](Server &s, CmdContext &) { s.audio->moveStream(index, name); });
            it.selected = [&s, index, sink] {
                const AudioStream *st = s.audio->stream(index);
                return st && st->sink == sink;
            };
            it.closeOnActivate = false;
        }
    };
    return m;
}

// the programs playing, a submenu each (the program's name; with several
// streams of one program also what each plays)
std::unique_ptr<Menu> audioStreamsMenu(Server &s) {
    auto m = std::make_unique<Menu>(s, "Applications");
    m->populate = [](Menu &menu) {
        Server &s = menu.server;
        const auto &streams = s.audio->setup().streams;
        if (streams.empty())
            menu.addNop("Nothing is playing");
        for (const AudioStream &st : streams) {
            int same = 0;
            for (const AudioStream &o : streams)
                same += o.app == st.app;
            std::string label = same > 1 && !st.media.empty() ? st.app + ": " + st.media : st.app;
            menu.addSubmenu(label, audioStreamMenu(s, st.app, st.index));
        }
    };
    return m;
}

} // namespace

std::unique_ptr<Menu> buildVolumeMenu(Server &s) {
    auto m = std::make_unique<Menu>(s, "Volume");
    m->populate = [](Menu &menu) {
        Server &s = menu.server;
        s.audio->follow();
        menu.addInt("Volume", 0, 100, 5, [&s] { return s.audio->output() ? s.audio->output()->percent : 0; },
                    [](Server &s, int v) { s.audio->setVolume(v); });
        auto &mute = menu.addAction("Mute", [](Server &s, CmdContext &) { s.audio->toggleMute(false); });
        mute.selected = [&s] { return s.audio->output() && s.audio->output()->muted; };
        mute.closeOnActivate = false;
        auto &mic = menu.addAction("Mute microphone", [](Server &s, CmdContext &) { s.audio->toggleMute(true); });
        mic.selected = [&s] { return s.audio->inputMuted().value_or(false); };
        mic.closeOnActivate = false;
        // like pasystray: the outputs, the inputs, the programs playing
        if (s.audio->hasSetup()) {
            menu.addSeparator();
            menu.addSubmenu("Output", audioDeviceMenu(s, false));
            menu.addSubmenu("Input", audioDeviceMenu(s, true));
            menu.addSubmenu("Applications", audioStreamsMenu(s));
        }
        menu.addSeparator();
        // the tool with its percentage or only the speaker (init-wayland)
        auto &percent = menu.addAction("Show percentage", [](Server &s, CmdContext &) {
            bool on = s.config.scrBool("toolbar.volumePercent", true);
            if (!s.config.setWayland("session.screen0.toolbar.volumePercent", on ? "false" : "true"))
                wlr_log(WLR_ERROR, "could not write %s", s.config.waylandPath().c_str());
            if (s.toolbar)
                s.toolbar->reconfigure();
        });
        percent.selected = [&s] { return s.config.scrBool("toolbar.volumePercent", true); };
        percent.closeOnActivate = false;
        menu.addAction("Mixer...", [](Server &s, CmdContext &) {
            s.spawn(s.config.scr("toolbar.volumeMixer", "pavucontrol"));
        });
    };
    return m;
}

// The keyboard layout button's menu: the layouts (the keymap's names, the
// active one checked; choosing one switches, two clicks: no switch by
// mistake) and layoutPerWindow.
std::unique_ptr<Menu> buildKeyboardLayoutMenu(Server &s) {
    auto m = std::make_unique<Menu>(s, "Keyboard Layout");
    m->populate = [](Menu &menu) {
        Server &s = menu.server;
        for (uint32_t i = 0; i < s.keyboardLayoutCount(); ++i) {
            std::string shortName = s.keyboardLayoutName(i);
            for (char &c : shortName)
                c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            std::string longName = s.keyboardLayoutLongName(i);
            std::string label = iequals(longName, shortName) ? shortName : longName + " (" + shortName + ")";
            auto &it = menu.addAction(label, [i](Server &s, CmdContext &) { s.setKeyboardLayout(i); });
            it.selected = [&s, i] { return s.keyboardLayout == i; };
        }
        menu.addSeparator();
        // layouts added or removed: session.keyboard.layout (and variant)
        // in init-wayland; not with a keymapFile (no layout list)
        auto cfg = [&s](const std::string &n) { return s.config.str(n); };
        auto env = [](const char *n) -> const char * { return getenv(n); };
        KeyboardSettings ks = resolveKeyboard(cfg, env, systemKeyboardConfig());
        if (ks.keymapFile.empty()) {
            uint32_t n = s.keyboardLayoutCount();
            if (n >= kMaxKeyboardLayouts) {
                menu.addNop("Add Layout: at most " + std::to_string(kMaxKeyboardLayouts));
            } else {
                auto add = std::make_unique<Menu>(s, "Add Layout");
                add->populate = [](Menu &am) {
                    Server &s = am.server;
                    static std::vector<XkbLayoutInfo> list;
                    if (list.empty())
                        list = parseXkbLayoutList(readFile(xkbLayoutListPath()));
                    auto choose = [](const std::string &code, const std::string &variant) {
                        return [code, variant](Server &s, CmdContext &) { s.addKeyboardLayout(code, variant); };
                    };
                    for (const XkbLayoutInfo &l : list) {
                        if (l.variants.empty()) {
                            am.addAction(l.name, choose(l.code, ""));
                            continue;
                        }
                        // the layout itself first, then its variants
                        auto sub = std::make_unique<Menu>(s, l.name);
                        sub->addAction(l.name, choose(l.code, ""));
                        sub->addSeparator();
                        for (const auto &[vcode, vname] : l.variants)
                            sub->addAction(vname, choose(l.code, vcode));
                        am.addSubmenu(l.name, std::move(sub));
                    }
                    if (list.empty())
                        am.addNop("(no XKB layout list)");
                };
                menu.addSubmenu("Add Layout", std::move(add));
            }
            if (n > 1) {
                auto rm = std::make_unique<Menu>(s, "Remove Layout");
                for (uint32_t i = 0; i < n; ++i) {
                    std::string shortName = s.keyboardLayoutName(i);
                    for (char &c : shortName)
                        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                    std::string longName = s.keyboardLayoutLongName(i);
                    std::string label = iequals(longName, shortName) ? shortName : longName + " (" + shortName + ")";
                    rm->addAction(label, [i](Server &s, CmdContext &) { s.removeKeyboardLayout(i); });
                }
                menu.addSubmenu("Remove Layout", std::move(rm));
            }
            menu.addSeparator();
        }
        auto &per = menu.addAction("Each window its own layout", [](Server &s, CmdContext &) {
            bool on = s.config.boolean("session.keyboard.layoutPerWindow", false);
            if (!s.config.setWayland("session.keyboard.layoutPerWindow", on ? "false" : "true"))
                wlr_log(WLR_ERROR, "could not write %s", s.config.waylandPath().c_str());
            // on: the focused window keeps the layout it has now
            if (!on && s.focused)
                s.focused->keyboardLayout = static_cast<int>(s.keyboardLayout);
        });
        per.selected = [&s] { return s.config.boolean("session.keyboard.layoutPerWindow", false); };
        per.closeOnActivate = false;
    };
    return m;
}

std::unique_ptr<Menu> buildMenuFromFile(Server &s, const std::string &path, std::vector<std::string> *files) {
    // the menu is built again on Reconfigure: the programs read again then
    // too (an entry edited in place does not change its directory)
    appMenuCache().loaded = false;
    forgetApplications();
    MenuFile mf = parseMenuFile(path);
    if (files)
        *files = mf.files;
    for (const auto &e : mf.errors)
        wlr_log(WLR_INFO, "menu: %s", e.c_str());
    if (mf.items.empty() && !mf.errors.empty()) {
        // no menu file (or nothing usable in it): the one a new user gets
        mf = parseMenuText(defaultFileText("menu"));
    }
    auto m = std::make_unique<Menu>(s, mf.title.empty() ? "Fluxbox" : mf.title);
    fillLevel(s, *m, mf.items, false);
    return m;
}

std::unique_ptr<Menu> buildWindowMenu(Server &s, const std::string &path, std::vector<std::string> *files) {
    MenuFile mf = parseMenuFile(path);
    if (files)
        *files = mf.files;
    if (mf.items.empty()) {
        mf = parseMenuText("[begin]\n[shade]\n[stick]\n[maximize]\n[iconify]\n[raise]\n[lower]\n"
                           "[sendto]\n[layer]\n[alpha]\n[separator]\n[close]\n[end]\n");
    }
    auto m = std::make_unique<Menu>(s, "");
    m->showTitle = true;
    addEntries(s, *m, mf.items, true);
    return m;
}

// a window's tabs, an item each (its title and icon; the active tab of the
// focused window marked; icons with clientMenu.usePixmap): choosing one
// shows that tab and focuses the window
static void addTabItems(Menu &menu, Window *w, bool mark) {
    Server &s = menu.server;
    for (Client *c : w->clients) {
        auto alive = [w, c](Server &srv) {
            return std::find(srv.windows.begin(), srv.windows.end(), w) != srv.windows.end() && w->indexOf(c) >= 0;
        };
        std::string title = w->clients.size() > 1 ? c->displayTitle() : w->title();
        auto &it = menu.addAction(title, [w, c, alive](Server &srv, CmdContext &) {
            if (!alive(srv))
                return;
            w->activateClient(c);
            if (w->minimized)
                w->deiconify(true);
            else {
                if (!w->onWorkspace(srv.currentWorkspace))
                    srv.setWorkspace(w->workspace);
                srv.focusWindow(w, true);
            }
        });
        if (mark)
            it.selected = [&s, w, c, alive] { return alive(s) && s.focused == w && w->active() == c; };
        if (s.config.scrBool("clientMenu.usePixmap", true))
            it.iconImage = [&s, c, alive](int px) -> cairo_surface_t * { return alive(s) ? c->icon(px) : nullptr; };
    }
}

std::unique_ptr<Menu> buildWorkspaceMenu(Server &s) {
    auto m = std::make_unique<Menu>(s, "Workspaces");
    m->populate = [](Menu &menu) {
        Server &s = menu.server;
        auto icons = std::make_unique<Menu>(s, "Icons");
        icons->populate = [](Menu &im) {
            for (Window *w : im.server.windows)
                if (w->minimized)
                    addTabItems(im, w, false);
            if (im.items.empty())
                im.addNop("(none)");
        };
        menu.addSubmenu("Icons", std::move(icons));
        menu.addSeparator();
        for (int i = 0; i < s.workspaceCount; ++i) {
            auto sub = std::make_unique<Menu>(s, s.workspaceName(i));
            sub->populate = [i](Menu &wm) {
                Server &s = wm.server;
                for (Window *w : s.windows) {
                    if (w->workspace != i && !w->sticky)
                        continue;
                    addTabItems(wm, w, false);
                }
                if (wm.items.empty())
                    wm.addNop("(empty)");
            };
            auto &it = menu.addSubmenu(s.workspaceName(i), std::move(sub));
            it.selected = [&s, i] { return s.currentWorkspace == i; };
            // clicking a workspace switches to it
            it.action = [i](Server &s, CmdContext &) { s.setWorkspace(i); };
        }
        menu.addSeparator();
        menu.addCommand("New Workspace", "AddWorkspace");
        menu.addCommand("Remove Last", "RemoveLastWorkspace");
    };
    return m;
}

std::unique_ptr<Menu> buildClientMenu(Server &s, const std::string &pattern) {
    auto m = std::make_unique<Menu>(s, "Windows");
    std::string pat = pattern;
    m->populate = [pat](Menu &menu) {
        ClientPattern p(pat);
        for (Window *w : menu.server.windows) {
            if (!p.empty() && !p.matches(w))
                continue;
            addTabItems(menu, w, true);
        }
        if (menu.items.empty())
            menu.addNop("(none)");
    };
    return m;
}

} // namespace fbwl
