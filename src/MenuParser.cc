// MenuParser.cc - builds Menu objects from fluxbox menu files and the
// dynamic menus (workspaces, window menu, styles, wallpapers, config).
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Background.hh"
#include "Client.hh"
#include "ClientPattern.hh"
#include "Menu.hh"
#include "MenuFile.hh"
#include "StringUtil.hh"
#include "Toolbar.hh"
#include "Window.hh"

#include <algorithm>

namespace fbwl {

namespace {

bool isImage(const std::string &f) {
    std::string l = toLower(f);
    for (const char *ext : {".png", ".jpg", ".jpeg", ".gif", ".bmp", ".xpm", ".svg", ".webp", ".tif", ".tiff", ".jxl"})
        if (l.size() > strlen(ext) && l.compare(l.size() - strlen(ext), strlen(ext), ext) == 0)
            return true;
    return false;
}

std::unique_ptr<Menu> stylesMenu(Server &s, const std::string &title, const std::string &dir) {
    auto m = std::make_unique<Menu>(s, title);
    std::string d = expandPath(dir);
    m->populate = [d](Menu &menu) {
        for (const auto &f : listDirectory(d)) {
            std::string path = d + "/" + f;
            std::string name = f;
            if (name.size() > 4 && name.compare(name.size() - 4, 4, ".cfg") == 0)
                continue;
            auto &it = menu.addAction(name, [path](Server &s, CmdContext &) { s.setStyle(path); });
            it.selected = [&s = menu.server, path] { return s.theme.stylePath() == path; };
        }
        if (menu.items.empty())
            menu.addNop("(no styles)");
    };
    return m;
}

std::unique_ptr<Menu> wallpapersMenu(Server &s, const std::string &title, const std::string &dir,
                                     const std::string &cmd) {
    auto m = std::make_unique<Menu>(s, title);
    std::string d = expandPath(dir);
    std::string command = cmd.empty() ? "fbsetbg" : cmd;
    m->populate = [d, command](Menu &menu) {
        for (const auto &f : listDirectory(d)) {
            std::string path = d + "/" + f;
            if (isDirectory(path) || !isImage(f))
                continue;
            menu.addAction(f, [command, path](Server &s, CmdContext &) {
                std::string full = command + " '" + path + "'";
                if (!s.background || !s.background->handleCommand(full))
                    s.spawn(full);
            });
        }
        if (menu.items.empty())
            menu.addNop("(no wallpapers)");
    };
    return m;
}

std::unique_ptr<Menu> configMenu(Server &s, const std::string &title) {
    auto m = std::make_unique<Menu>(s, title.empty() ? "Configuration" : title);
    m->populate = [](Menu &menu) {
        Server &s = menu.server;
        auto focus = std::make_unique<Menu>(s, "Focus Model");
        for (auto [label, value] : {std::pair{"Click To Focus", "ClickFocus"},
                                    std::pair{"Mouse Focus", "MouseFocus"},
                                    std::pair{"Strict Mouse Focus", "StrictMouseFocus"}}) {
            std::string v = value;
            auto &it = focus->addAction(label, [v](Server &s, CmdContext &) {
                s.config.setScr("focusModel", v);
                s.reconfigure();
            });
            it.selected = [&s, v] { return iequals(s.config.scr("focusModel", "ClickFocus"), v); };
            it.closeOnActivate = false;
        }
        menu.addSubmenu("Focus Model", std::move(focus));

        auto placement = std::make_unique<Menu>(s, "Window Placement");
        for (const char *v : {"RowSmartPlacement", "ColSmartPlacement", "RowMinOverlapPlacement",
                              "ColMinOverlapPlacement", "CascadePlacement", "UnderMousePlacement"}) {
            std::string val = v;
            auto &it = placement->addAction(val, [val](Server &s, CmdContext &) {
                s.config.setScr("windowPlacement", val);
                s.saveRC();
            });
            it.selected = [&s, val] { return iequals(s.config.scr("windowPlacement", "RowSmartPlacement"), val); };
            it.closeOnActivate = false;
        }
        menu.addSubmenu("Window Placement", std::move(placement));

        auto toggle = [&](const std::string &label, const std::string &res, bool def) {
            auto &it = menu.addAction(label, [res, def](Server &s, CmdContext &) {
                s.config.setScr(res, s.config.scrBool(res, def) ? "false" : "true");
                s.reconfigure();
            });
            it.selected = [&s, res, def] { return s.config.scrBool(res, def); };
            it.closeOnActivate = false;
        };
        toggle("Auto Raise", "autoRaise", false);
        toggle("Click Raises", "clickRaises", true);
        toggle("Focus New Windows", "focusNewWindows", true);
        toggle("Opaque Window Moving", "opaqueMove", true);
        toggle("Workspace Warping", "workspacewarping", true);
        toggle("Full Maximization", "fullMaximization", false);
        toggle("Toolbar Visible", "toolbar.visible", true);
        toggle("Toolbar Auto Hide", "toolbar.autoHide", false);
        toggle("Toolbar Maximize Over", "toolbar.maxOver", false);
    };
    return m;
}

void addEntries(Server &s, Menu &m, const std::vector<MenuEntry> &entries, bool window_menu);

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
            if (ctx.win)
                ctx.win->setAlpha(a, a);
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
            addEntries(s, *sub, e.children, wm);
            m.addSubmenu(label, std::move(sub), e.icon);
        } else if (t == "exit") {
            m.addCommand(label.empty() ? "Exit" : label, "Exit", e.icon);
        } else if (t == "restart") {
            m.addCommand(label.empty() ? "Restart" : label, "Restart " + e.command, e.icon);
        } else if (t == "reconfig") {
            m.addCommand(label.empty() ? "Reload config" : label, "Reconfigure", e.icon);
        } else if (t == "style") {
            m.addCommand(label, "SetStyle " + e.command, e.icon);
        } else if (t == "stylesdir" || t == "stylesmenu") {
            // [stylesdir] (dir)  or  [stylesmenu] (label) {dir}
            std::string dir = e.command.empty() ? label : e.command;
            std::string title = e.command.empty() ? "Styles" : label;
            if (t == "stylesdir" && e.command.empty()) {
                // inline the styles into this menu
                auto tmp = stylesMenu(s, title, dir);
                m.addSubmenu(title, std::move(tmp), e.icon);
            } else {
                m.addSubmenu(title, stylesMenu(s, title, dir), e.icon);
            }
        } else if (t == "wallpapers" || t == "wallpapermenu" || t == "rootcommands") {
            std::string dir = label.empty() ? "~/.fluxbox/backgrounds" : label;
            m.addSubmenu(baseName(expandPath(dir)), wallpapersMenu(s, baseName(expandPath(dir)), dir, e.command), e.icon);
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
            // needs a text input dialog, not available yet
        } else if (t == "sendto") {
            m.addSubmenu(label.empty() ? "Send To..." : label, windowMenuSendTo(s));
        } else if (t == "layer") {
            m.addSubmenu(label.empty() ? "Layer..." : label, windowMenuLayer(s));
        } else if (t == "alpha") {
            m.addSubmenu(label.empty() ? "Transparency" : label, windowMenuAlpha(s));
        } else if (t == "extramenus") {
            // fluxbox adds remember menus here; not implemented
        } else if (t == "begin" || t == "end" || t == "encoding" || t == "endencoding") {
        } else {
            wlr_log(WLR_INFO, "menu: unsupported tag [%s]", t.c_str());
        }
    }
}

} // namespace

std::unique_ptr<Menu> buildMenuFromFile(Server &s, const std::string &path) {
    MenuFile mf = parseMenuFile(path);
    for (const auto &e : mf.errors)
        wlr_log(WLR_INFO, "menu: %s", e.c_str());
    auto m = std::make_unique<Menu>(s, mf.title.empty() ? "Fluxbox" : mf.title);
    if (mf.items.empty() && !mf.errors.empty()) {
        m->addCommand("Terminal", "Exec foot");
        m->addCommand("Reconfigure", "Reconfigure");
        m->addSubmenu("Workspaces", buildWorkspaceMenu(s));
        m->addSubmenu("Configuration", configMenu(s, ""));
        m->addSeparator();
        m->addCommand("Exit", "Exit");
        return m;
    }
    addEntries(s, *m, mf.items, false);
    return m;
}

std::unique_ptr<Menu> buildWindowMenu(Server &s, const std::string &path) {
    MenuFile mf = parseMenuFile(path);
    if (mf.items.empty()) {
        mf = parseMenuText("[begin]\n[shade]\n[stick]\n[maximize]\n[iconify]\n[raise]\n[lower]\n"
                           "[sendto]\n[layer]\n[alpha]\n[separator]\n[close]\n[end]\n");
    }
    auto m = std::make_unique<Menu>(s, "");
    m->showTitle = true;
    addEntries(s, *m, mf.items, true);
    return m;
}

std::unique_ptr<Menu> buildWorkspaceMenu(Server &s) {
    auto m = std::make_unique<Menu>(s, "Workspaces");
    m->populate = [](Menu &menu) {
        Server &s = menu.server;
        auto icons = std::make_unique<Menu>(s, "Icons");
        icons->populate = [](Menu &im) {
            for (Window *w : im.server.windows)
                if (w->minimized)
                    im.addAction(w->title(), [w](Server &s, CmdContext &) {
                        if (std::find(s.windows.begin(), s.windows.end(), w) != s.windows.end())
                            w->deiconify(true);
                    });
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
                    wm.addAction(w->title(), [w](Server &s, CmdContext &) {
                        if (std::find(s.windows.begin(), s.windows.end(), w) == s.windows.end())
                            return;
                        if (w->minimized)
                            w->deiconify(true);
                        else {
                            s.setWorkspace(w->workspace);
                            s.focusWindow(w, true);
                        }
                    });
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
            auto &it = menu.addAction(w->title(), [w](Server &s, CmdContext &) {
                if (std::find(s.windows.begin(), s.windows.end(), w) == s.windows.end())
                    return;
                if (w->minimized)
                    w->deiconify(true);
                else {
                    if (!w->onWorkspace(s.currentWorkspace))
                        s.setWorkspace(w->workspace);
                    s.focusWindow(w, true);
                }
            });
            it.selected = [&s = menu.server, w] { return s.focused == w; };
        }
        if (menu.items.empty())
            menu.addNop("(none)");
    };
    return m;
}

} // namespace fbwl
