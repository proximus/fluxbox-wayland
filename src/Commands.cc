// Commands.cc - executable fluxbox commands.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Commands.hh"
#include "Audio.hh"
#include "IconTheme.hh"
#include "Programs.hh"
#include "MimeDefaults.hh"
#include "Brightness.hh"
#include "Mpris.hh"

#include "FocusProtection.hh"
#include "Background.hh"
#include "Client.hh"
#include "ClientPattern.hh"
#include "Keys.hh"
#include "Menu.hh"
#include "ResizeDirection.hh"
#include "Output.hh"
#include "ScreenIdle.hh"
#include "Server.hh"
#include "StringUtil.hh"
#include "Slit.hh"
#include "TextDialog.hh"
#include "Toolbar.hh"
#include "Window.hh"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>

namespace fbwl {

namespace {

using Fn = std::function<void(Server &, CmdContext &)>;

class FnCommand : public Command {
public:
    explicit FnCommand(Fn f, bool repeat = false) : m_fn(std::move(f)), m_repeat(repeat) {}
    void execute(Server &s, CmdContext &ctx) override { m_fn(s, ctx); }
    bool repeatable() const override { return m_repeat; }

private:
    Fn m_fn;
    bool m_repeat;
};

class MacroCommand : public Command {
public:
    std::vector<std::unique_ptr<Command>> cmds;
    void execute(Server &s, CmdContext &ctx) override {
        for (auto &c : cmds)
            if (c)
                c->execute(s, ctx);
    }
};

class ToggleCommand : public Command {
public:
    std::vector<std::unique_ptr<Command>> cmds;
    size_t next = 0;
    void execute(Server &s, CmdContext &ctx) override {
        if (cmds.empty())
            return;
        auto &c = cmds[next];
        next = (next + 1) % cmds.size();
        if (c)
            c->execute(s, ctx);
    }
};

class IfCommand : public Command {
public:
    std::unique_ptr<Condition> cond;
    std::unique_ptr<Command> then_, else_;
    void execute(Server &s, CmdContext &ctx) override {
        if (cond && cond->eval(s, ctx)) {
            if (then_)
                then_->execute(s, ctx);
        } else if (else_) {
            else_->execute(s, ctx);
        }
    }
};

class DelayCommand : public Command {
public:
    std::unique_ptr<Command> cmd;
    int ms = 200;
    wl_event_source *timer = nullptr;
    Server *server = nullptr;
    CmdContext saved;
    ~DelayCommand() override {
        if (timer)
            wl_event_source_remove(timer);
    }
    void execute(Server &s, CmdContext &ctx) override {
        server = &s;
        saved = ctx;
        saved.win = nullptr; // the window may be gone by then
        if (!timer)
            timer = wl_event_loop_add_timer(s.loop, [](void *data) -> int {
                auto *self = static_cast<DelayCommand *>(data);
                if (self->cmd)
                    self->cmd->execute(*self->server, self->saved);
                return 0;
            }, this);
        wl_event_source_timer_update(timer, ms);
    }
};

class ForEachCommand : public Command {
public:
    std::unique_ptr<Command> cmd;
    std::unique_ptr<Condition> cond;
    void execute(Server &s, CmdContext &ctx) override {
        std::vector<Window *> list = s.windows;
        for (Window *w : list) {
            // the list may change while executing
            if (std::find(s.windows.begin(), s.windows.end(), w) == s.windows.end())
                continue;
            CmdContext c = ctx;
            c.win = w;
            c.client = nullptr;
            if (cond && !cond->eval(s, c))
                continue;
            if (cmd)
                cmd->execute(s, c);
        }
    }
};

// --- conditions -------------------------------------------------------------------

class MatchCondition : public Condition {
public:
    ClientPattern pattern;
    bool eval(Server &s, CmdContext &ctx) override {
        Window *w = ctx.win ? ctx.win : s.focused;
        return w && pattern.matches(w, ctx.client);
    }
};

class LogicCondition : public Condition {
public:
    enum Op { And, Or, Xor, Not, Some, Every } op;
    std::vector<std::unique_ptr<Condition>> conds;
    bool eval(Server &s, CmdContext &ctx) override {
        switch (op) {
        case Not:
            return !conds.empty() && !conds[0]->eval(s, ctx);
        case And:
            for (auto &c : conds)
                if (!c->eval(s, ctx))
                    return false;
            return true;
        case Or:
            for (auto &c : conds)
                if (c->eval(s, ctx))
                    return true;
            return false;
        case Xor: {
            bool r = false;
            for (auto &c : conds)
                r ^= c->eval(s, ctx);
            return r;
        }
        case Some:
        case Every: {
            Window *w = ctx.win ? ctx.win : s.focused;
            if (!w || conds.empty())
                return false;
            for (Client *c : w->clients) {
                CmdContext sub = ctx;
                sub.client = c;
                bool r = conds[0]->eval(s, sub);
                if (op == Some && r)
                    return true;
                if (op == Every && !r)
                    return false;
            }
            return op == Every;
        }
        }
        return false;
    }
};

std::unique_ptr<Condition> buildCondition(Server &s, const ParsedCommand &pc) {
    if (pc.name == "matches") {
        auto c = std::make_unique<MatchCondition>();
        c->pattern.parse(pc.args);
        return c;
    }
    static const std::map<std::string, LogicCondition::Op> ops = {
        {"and", LogicCondition::And}, {"or", LogicCondition::Or}, {"xor", LogicCondition::Xor},
        {"not", LogicCondition::Not}, {"some", LogicCondition::Some}, {"every", LogicCondition::Every},
    };
    auto it = ops.find(pc.name);
    if (it == ops.end()) {
        wlr_log(WLR_ERROR, "unknown condition '%s'", pc.name.c_str());
        return nullptr;
    }
    auto c = std::make_unique<LogicCondition>();
    c->op = it->second;
    for (const auto &child : pc.children)
        if (auto cc = buildCondition(s, child))
            c->conds.push_back(std::move(cc));
    return c;
}

// --- helpers ------------------------------------------------------------------------

Window *target(Server &s, CmdContext &ctx) {
    Window *w = ctx.win ? ctx.win : s.focused;
    // the window may have been destroyed by an earlier command of a macro
    if (w && std::find(s.windows.begin(), s.windows.end(), w) == s.windows.end())
        return nullptr;
    return w;
}

Fn onWindow(std::function<void(Server &, Window *, CmdContext &)> f) {
    return [f](Server &s, CmdContext &ctx) {
        if (Window *w = target(s, ctx))
            f(s, w, ctx);
    };
}

int argInt(const std::string &args, size_t idx, int def) {
    auto parts = splitWs(args);
    if (idx < parts.size())
        if (auto v = toInt(parts[idx]))
            return *v;
    return def;
}

// "+10" / "-10" relative, else absolute
std::pair<int, bool> relInt(const std::string &s) {
    std::string t = trim(s);
    bool rel = !t.empty() && (t[0] == '+' || t[0] == '-');
    return {toInt(t).value_or(0), rel};
}

// Parses "{static groups} (pattern)" style cycling options
void cycleArgs(const std::string &args, std::string &opts, std::string &pattern) {
    std::string rest;
    auto groups = braceGroups(args, &rest);
    opts = groups.empty() ? "" : toLower(groups[0]);
    pattern = rest;
    // legacy numeric options: 1 = groups, 2 = static (fluxbox 0.9)
    if (groups.empty()) {
        auto parts = splitWs(rest);
        if (!parts.empty())
            if (auto n = toInt(parts[0])) {
                if (*n & 1)
                    opts += " groups";
                if (*n & 2)
                    opts += " static";
                pattern = trim(rest.substr(parts[0].size()));
            }
    }
}

static_assert(uint32_t(EDGE_TOP) == uint32_t(WLR_EDGE_TOP) && uint32_t(EDGE_BOTTOM) == uint32_t(WLR_EDGE_BOTTOM) &&
                  uint32_t(EDGE_LEFT) == uint32_t(WLR_EDGE_LEFT) && uint32_t(EDGE_RIGHT) == uint32_t(WLR_EDGE_RIGHT),
              "ResizeEdge must match wlr_edges");

// fluxbox semantics, see ResizeDirection.cc
uint32_t parseResizeCorner(const std::string &arg, Window *w, double cx, double cy) {
    wlr_box fb = w->frameBox();
    return resizeEdgesFor(arg, static_cast<int>(cx) - fb.x, static_cast<int>(cy) - fb.y, fb.width, fb.height);
}

void arrangeWindows(Server &s, const std::string &how, const std::string &pattern) {
    Output *o = s.cursorOutput();
    if (!o)
        return;
    ClientPattern pat(pattern);
    std::vector<Window *> list;
    for (Window *w : s.windows)
        if (w->isVisible() && !w->fullscreen && w->layer != Layer::Desktop && w->layer != Layer::Dock &&
            s.outputForWindow(w) == o && (pat.empty() || pat.matches(w)))
            list.push_back(w);
    if (list.empty())
        return;
    wlr_box a = s.usableArea(o);
    int n = static_cast<int>(list.size());
    int cols, rows;
    if (how == "vertical") {
        cols = n;
        rows = 1;
    } else if (how == "horizontal") {
        cols = 1;
        rows = n;
    } else {
        cols = static_cast<int>(std::ceil(std::sqrt(double(n))));
        rows = (n + cols - 1) / cols;
    }
    for (int i = 0; i < n; ++i) {
        Window *w = list[i];
        if (w->maxH || w->maxV)
            w->setMaximized(false, false);
        int c = i % cols, r = i / cols;
        int cw = a.width / cols, rh = a.height / rows;
        // the last row takes the remaining columns' space
        int in_row = (r == rows - 1) ? n - r * cols : cols;
        if (r == rows - 1)
            cw = a.width / in_row;
        int fx = a.x + c * cw, fy = a.y + r * rh;
        w->moveResizeFrame(fx, fy, cw, rh);
    }
}

void deiconifyCmd(Server &s, const std::string &args) {
    auto parts = splitWs(toLower(args));
    std::string mode = parts.empty() ? "lastworkspace" : parts[0];
    std::string dest = parts.size() > 1 ? parts[1] : "current";
    std::vector<Window *> candidates;
    // most recently focused first
    for (Window *w : s.focusOrder)
        if (w->minimized)
            candidates.push_back(w);
    for (Window *w : s.windows)
        if (w->minimized && std::find(candidates.begin(), candidates.end(), w) == candidates.end())
            candidates.push_back(w);
    bool all = mode == "all" || mode == "allworkspace";
    bool ws_only = mode == "allworkspace" || mode == "lastworkspace";
    for (Window *w : candidates) {
        if (ws_only && !w->onWorkspace(s.currentWorkspace))
            continue;
        if (dest == "current")
            w->workspace = s.currentWorkspace;
        w->deiconify(dest != "originquiet");
        if (!all)
            break;
    }
}

} // namespace

std::unique_ptr<Command> buildCommand(Server &s, const std::string &text) {
    auto pc = parseCommand(text);
    if (!pc)
        return nullptr;
    return buildCommand(s, *pc);
}

namespace {

using Factory = std::function<Fn(const std::string &args)>;

const std::map<std::string, Factory> &factories() {
    static std::map<std::string, Factory> f;
    if (!f.empty())
        return f;

    // --- programs and session ---------------------------------------------------
    auto exec = [](const std::string &a) -> Fn {
        return [a](Server &s, CmdContext &) {
            if (s.background && s.background->handleCommand(a))
                return;
            // fbrun (fluxbox' stock "Mod1 F2 :Exec fbrun") is an X11
            // program: the built-in run dialog instead, in the style
            std::string t = trim(a);
            std::string prog = t.substr(0, t.find_first_of(" \t"));
            if (baseName(prog) == "fbrun") {
                openRunDialog(s);
                return;
            }
            s.spawn(a);
        };
    };
    f["exec"] = f["execute"] = f["execcommand"] = exec;

    // --- the special keys (fluxbox-wayland) ----------------------------------------
    // SetVolume +5% / -5% / 50%: the default output, kept within 0..100 %
    f["setvolume"] = [](const std::string &a) -> Fn {
        std::optional<LevelChange> c = parseLevelChange(a);
        return [c, a](Server &s, CmdContext &) {
            if (!c) {
                wlr_log(WLR_ERROR, "SetVolume %s: +5%%, -5%% or 50%%", a.c_str());
                return;
            }
            s.audio->changeVolume(*c);
        };
    };
    f["togglemute"] = [](const std::string &) -> Fn { return [](Server &s, CmdContext &) { s.audio->toggleMute(false); }; };
    f["togglemicmute"] = [](const std::string &) -> Fn {
        return [](Server &s, CmdContext &) { s.audio->toggleMute(true); };
    };
    // SetBrightness +10% / -10% / 50%: the monitor under the pointer
    f["setbrightness"] = [](const std::string &a) -> Fn {
        std::optional<LevelChange> c = parseLevelChange(a);
        return [c, a](Server &s, CmdContext &) {
            if (!c) {
                wlr_log(WLR_ERROR, "SetBrightness %s: +10%%, -10%% or 50%%", a.c_str());
                return;
            }
            Output *o = s.cursorOutput();
            if (o)
                s.brightness->change(o->name(), *c);
        };
    };
    // OpenDefault browser|mail|files|calculator: the user's default program
    // (mimeapps.list), the calculator by its category
    f["opendefault"] = [](const std::string &a) -> Fn {
        std::string kind = toLower(trim(a));
        return [kind](Server &s, CmdContext &) {
            std::vector<std::string> dirs = applicationDirs();
            DesktopEnv env = currentDesktopEnv();
            const std::vector<DesktopApp> &apps = cachedApplications(dirs, env); // the cache's own
            const DesktopApp *app = nullptr;
            if (kind == "calculator") {
                app = appWithCategory("Calculator", apps);
            } else {
                std::vector<std::string> types = defaultKindTypes(kind);
                if (types.empty()) {
                    wlr_log(WLR_ERROR, "OpenDefault %s: browser, mail, files or calculator", kind.c_str());
                    return;
                }
                std::vector<std::string> texts;
                for (const std::string &f : mimeappsFiles(currentMimeEnv())) {
                    bool ok = false;
                    std::string t = readFile(f, &ok);
                    if (ok)
                        texts.push_back(t);
                }
                app = defaultAppFor(types, texts, apps);
            }
            if (!app) {
                wlr_log(WLR_ERROR, "OpenDefault %s: no program for it is installed", kind.c_str());
                return;
            }
            s.spawn(app->command);
        };
    };
    // Screenshot: flameshot's own (an area, then what to do with it), else
    // grim: with slurp an area, else the whole screen, into the pictures folder
    f["screenshot"] = [](const std::string &) -> Fn {
        return [](Server &s, CmdContext &) {
            const char *path = getenv("PATH");
            if (!findProgram("flameshot", path).empty()) {
                s.spawn("flameshot gui");
                return;
            }
            if (findProgram("grim", path).empty()) {
                wlr_log(WLR_ERROR, "Screenshot: neither flameshot nor grim is installed");
                return;
            }
            std::string area = findProgram("slurp", path).empty() ? "" : "-g \"$(slurp)\" ";
            s.spawn("d=$(xdg-user-dir PICTURES 2>/dev/null); [ -d \"$d\" ] || d=\"$HOME/Pictures\"; mkdir -p \"$d\"; "
                    "grim " + area + "\"$d/Screenshot-$(date +%Y-%m-%d-%H%M%S).png\"");
        };
    };
    // the playing media player (MPRIS)
    auto media = [](Mpris::Command c) {
        return [c](const std::string &) -> Fn {
            return [c](Server &s, CmdContext &) {
                if (s.mpris)
                    s.mpris->send(c);
            };
        };
    };
    f["mediaplaypause"] = media(Mpris::Command::PlayPause);
    f["medianext"] = media(Mpris::Command::Next);
    f["mediaprevious"] = media(Mpris::Command::Previous);
    f["mediastop"] = media(Mpris::Command::Stop);
    f["exit"] = f["quit"] = [](const std::string &) -> Fn { return [](Server &s, CmdContext &) { s.quit(); }; };
    f["restart"] = [](const std::string &a) -> Fn { return [a](Server &s, CmdContext &) { s.restart(a); }; };
    f["reconfig"] = f["reconfigure"] = [](const std::string &) -> Fn {
        return [](Server &s, CmdContext &) { s.reconfigure(); };
    };
    f["reloadstyle"] = [](const std::string &) -> Fn { return [](Server &s, CmdContext &) { s.reloadStyle(); }; };
    // NextKeyboardLayout, PrevKeyboardLayout, SetKeyboardLayout <n or name>:
    // the layouts of session.keyboard.layout (fluxbox-wayland)
    f["nextkeyboardlayout"] = [](const std::string &) -> Fn {
        return [](Server &s, CmdContext &) { s.setKeyboardLayout((s.keyboardLayout + 1) % s.keyboardLayoutCount()); };
    };
    f["prevkeyboardlayout"] = [](const std::string &) -> Fn {
        return [](Server &s, CmdContext &) {
            uint32_t n = s.keyboardLayoutCount();
            s.setKeyboardLayout((s.keyboardLayout + n - 1) % n);
        };
    };
    f["setkeyboardlayout"] = [](const std::string &a) -> Fn {
        std::string want = trim(a);
        return [want](Server &s, CmdContext &) {
            uint32_t n = s.keyboardLayoutCount();
            if (auto num = toInt(want); num && *num >= 1 && static_cast<uint32_t>(*num) <= n) {
                s.setKeyboardLayout(static_cast<uint32_t>(*num - 1));
                return;
            }
            for (uint32_t i = 0; i < n; ++i)
                if (iequals(s.keyboardLayoutName(i), want)) {
                    s.setKeyboardLayout(i);
                    return;
                }
            wlr_log(WLR_ERROR, "SetKeyboardLayout %s: no such layout", want.c_str());
        };
    };
    // ScreenOff: the monitors off until the next input (fluxbox-wayland)
    f["screenoff"] = [](const std::string &) -> Fn {
        return [](Server &s, CmdContext &) {
            if (s.screenIdle)
                s.screenIdle->offNow();
        };
    };
    // SetOutputMode [<output>] <WxH[@Hz]>: try a display mode (fluxbox-wayland;
    // like the menu: kept only when confirmed, else back after 15 s)
    f["setoutputmode"] = [](const std::string &a) -> Fn {
        return [a](Server &s, CmdContext &) {
            auto w = splitWs(a);
            if (w.empty())
                return;
            Output *o = w.size() > 1 ? s.outputByName(w[0]) : (s.outputs.empty() ? nullptr : s.outputs.front());
            ModeSetting ms;
            if (!o || !parseModeSetting(w.back(), ms)) {
                wlr_log(WLR_ERROR, "SetOutputMode %s: unknown output or mode", a.c_str());
                return;
            }
            ModeInfo want{ms.width, ms.height, ms.refresh, false};
            if (ms.refresh == 0) { // the highest rate of that size
                std::vector<ModeInfo> infos = o->modeInfos();
                int idx = findMode(infos, ms);
                if (idx >= 0)
                    want = infos[idx];
            }
            s.tryOutputMode(o, want);
        };
    };
    f["setstyle"] = [](const std::string &a) -> Fn {
        return [a](Server &s, CmdContext &) { s.setStyle(expandPath(a)); };
    };
    f["saverc"] = [](const std::string &) -> Fn { return [](Server &s, CmdContext &) { s.saveRC(); }; };
    f["setenv"] = f["export"] = [](const std::string &a) -> Fn {
        return [a](Server &, CmdContext &) {
            std::string t = trim(a);
            size_t sp = t.find_first_of(" \t=");
            if (sp == std::string::npos)
                return;
            std::string name = t.substr(0, sp);
            std::string val = trim(t.substr(sp + 1));
            setenv(name.c_str(), val.c_str(), 1);
        };
    };
    f["setresourcevalue"] = [](const std::string &a) -> Fn {
        return [a](Server &s, CmdContext &) {
            auto parts = splitWs(a);
            if (parts.size() < 2)
                return;
            std::string val = trim(a.substr(a.find(parts[0]) + parts[0].size()));
            // saved like fluxbox' SetResourceValueCmd (save_rc), so a later
            // Reconfigure, which reads init again, keeps it
            s.config.set(parts[0], val);
            s.saveRC();
            s.reconfigure();
        };
    };
    f["keymode"] = [](const std::string &a) -> Fn {
        return [a](Server &s, CmdContext &) {
            auto parts = splitWs(a);
            s.setKeyMode(parts.empty() ? "default" : parts[0]);
            if (parts.size() > 1 && s.keys)
                s.keys->setModeExitKey(trim(a.substr(a.find(parts[1]))));
        };
    };

    // --- menus ------------------------------------------------------------------------
    f["rootmenu"] = [](const std::string &) -> Fn {
        return [](Server &s, CmdContext &ctx) {
            if (s.rootMenu)
                s.showMenu(s.rootMenu.get(), int(ctx.x), int(ctx.y), ctx.fromKeyboard);
        };
    };
    f["workspacemenu"] = [](const std::string &) -> Fn {
        return [](Server &s, CmdContext &ctx) {
            if (s.workspaceMenu)
                s.showMenu(s.workspaceMenu.get(), int(ctx.x), int(ctx.y), ctx.fromKeyboard);
        };
    };
    f["windowmenu"] = [](const std::string &) -> Fn {
        return [](Server &s, CmdContext &ctx) {
            if (Window *w = target(s, ctx))
                s.showWindowMenu(w, int(ctx.x), int(ctx.y), ctx.fromKeyboard);
        };
    };
    f["clientmenu"] = [](const std::string &a) -> Fn {
        return [a](Server &s, CmdContext &ctx) { s.showClientMenu(a, int(ctx.x), int(ctx.y), ctx.fromKeyboard); };
    };
    f["custommenu"] = [](const std::string &a) -> Fn {
        return [a](Server &s, CmdContext &ctx) {
            s.customMenu = buildMenuFromFile(s, expandPath(a));
            if (s.customMenu)
                s.showMenu(s.customMenu.get(), int(ctx.x), int(ctx.y), ctx.fromKeyboard);
        };
    };
    f["hidemenus"] = [](const std::string &) -> Fn { return [](Server &s, CmdContext &) { s.hideMenus(); }; };

    // --- workspaces -------------------------------------------------------------------
    f["workspace"] = [](const std::string &a) -> Fn {
        int n = argInt(a, 0, 1);
        return [n](Server &s, CmdContext &) { s.setWorkspace(n - 1); };
    };
    f["nextworkspace"] = [](const std::string &a) -> Fn {
        int n = argInt(a, 0, 1);
        return [n](Server &s, CmdContext &) { s.nextWorkspace(n == 0 ? 1 : n, true); };
    };
    f["prevworkspace"] = [](const std::string &a) -> Fn {
        int n = argInt(a, 0, 1);
        return [n](Server &s, CmdContext &) { s.nextWorkspace(-(n == 0 ? 1 : n), true); };
    };
    f["rightworkspace"] = [](const std::string &a) -> Fn {
        int n = argInt(a, 0, 1);
        return [n](Server &s, CmdContext &) { s.nextWorkspace(n, false); };
    };
    f["leftworkspace"] = [](const std::string &a) -> Fn {
        int n = argInt(a, 0, 1);
        return [n](Server &s, CmdContext &) { s.nextWorkspace(-n, false); };
    };
    f["addworkspace"] = [](const std::string &) -> Fn { return [](Server &s, CmdContext &) { s.addWorkspace(); }; };
    f["removelastworkspace"] = [](const std::string &) -> Fn {
        return [](Server &s, CmdContext &) { s.removeLastWorkspace(); };
    };
    f["setworkspacename"] = [](const std::string &a) -> Fn {
        return [a](Server &s, CmdContext &) { s.setWorkspaceName(s.currentWorkspace, trim(a)); };
    };
    f["showdesktop"] = [](const std::string &) -> Fn { return [](Server &s, CmdContext &) { s.showDesktop(); }; };
    f["deiconify"] = [](const std::string &a) -> Fn { return [a](Server &s, CmdContext &) { deiconifyCmd(s, a); }; };
    f["closeallwindows"] = [](const std::string &) -> Fn {
        return [](Server &s, CmdContext &) {
            for (Window *w : std::vector<Window *>(s.windows))
                w->close();
        };
    };
    for (const char *n : {"arrangewindows", "arrangewindowsvertical", "arrangewindowshorizontal",
                          "arrangewindowsstackleft", "arrangewindowsstackright",
                          "arrangewindowsstacktop", "arrangewindowsstackbottom", "unclutter"}) {
        std::string name = n;
        f[name] = [name](const std::string &a) -> Fn {
            std::string how = "grid";
            if (name.find("vertical") != std::string::npos || name.find("stackleft") != std::string::npos ||
                name.find("stackright") != std::string::npos)
                how = "vertical";
            else if (name.find("horizontal") != std::string::npos || name.find("stacktop") != std::string::npos ||
                     name.find("stackbottom") != std::string::npos)
                how = "horizontal";
            return [how, a](Server &s, CmdContext &) { arrangeWindows(s, how, a); };
        };
    }

    // --- focus cycling ----------------------------------------------------------------
    auto cycle = [](int dir) {
        return [dir](const std::string &a) -> Fn {
            std::string opts, pattern;
            cycleArgs(a, opts, pattern);
            return [dir, opts, pattern](Server &s, CmdContext &) { s.cycleWindows(dir, opts, pattern); };
        };
    };
    f["nextwindow"] = cycle(1);
    f["prevwindow"] = cycle(-1);
    f["nextgroup"] = [](const std::string &a) -> Fn {
        std::string opts, pattern;
        cycleArgs(a, opts, pattern);
        opts += " groups";
        return [opts, pattern](Server &s, CmdContext &) { s.cycleWindows(1, opts, pattern); };
    };
    f["prevgroup"] = [](const std::string &a) -> Fn {
        std::string opts, pattern;
        cycleArgs(a, opts, pattern);
        opts += " groups";
        return [opts, pattern](Server &s, CmdContext &) { s.cycleWindows(-1, opts, pattern); };
    };
    f["gotowindow"] = [](const std::string &a) -> Fn {
        auto parts = splitWs(a);
        int n = parts.empty() ? 1 : toInt(parts[0]).value_or(1);
        std::string rest = parts.empty() ? "" : trim(a.substr(a.find(parts[0]) + parts[0].size()));
        std::string opts, pattern;
        cycleArgs(rest, opts, pattern);
        return [n, opts, pattern](Server &s, CmdContext &) {
            ClientPattern pat(pattern.empty() ? "(workspace=[current])" : pattern);
            std::vector<Window *> list;
            const bool st = opts.find("static") != std::string::npos;
            if (st) {
                for (Window *w : s.windows)
                    if (pat.matches(w) && !w->focusHidden)
                        list.push_back(w);
            } else {
                for (Window *w : s.focusOrder)
                    if (pat.matches(w) && !w->focusHidden)
                        list.push_back(w);
            }
            int idx = n > 0 ? n - 1 : static_cast<int>(list.size()) + n;
            if (idx >= 0 && idx < static_cast<int>(list.size())) {
                Window *w = list[idx];
                if (w->minimized)
                    w->deiconify(true);
                else
                    s.focusWindow(w, true);
            }
        };
    };
    // ClientPatternTest [{static}] (pattern): the windows that match, for
    // fluxbox-remote-wayland result, as fluxbox writes them: a line each,
    // its X11 window id (0x...) or "wayland", a tab, its title; "0" when
    // none matches; "-1", a tab and the column where a pattern that cannot
    // be read stops. In the focus order (those never focused after them,
    // in the order they were opened), with {static} in the order opened.
    f["clientpatterntest"] = [](const std::string &a) -> Fn {
        std::string opts, pattern;
        cycleArgs(a, opts, pattern);
        return [opts, pattern](Server &s, CmdContext &) {
            ClientPattern pat(pattern);
            if (pat.errorColumn() >= 0 || pat.empty()) {
                s.commandResult = "-1\t" + std::to_string(std::max(0, pat.errorColumn())) + "\n";
                return;
            }
            std::vector<Window *> order;
            if (opts.find("static") == std::string::npos)
                for (Window *w : s.focusOrder)
                    if (std::find(s.windows.begin(), s.windows.end(), w) != s.windows.end())
                        order.push_back(w);
            for (Window *w : s.windows)
                if (std::find(order.begin(), order.end(), w) == order.end())
                    order.push_back(w);
            std::string out;
            char id[16];
            for (Window *w : order) {
                if (!pat.matches(w))
                    continue;
                Client *c = w->active();
                uint32_t x = c ? c->x11Window() : 0;
                snprintf(id, sizeof id, "0x%x", x);
                out += (x ? std::string(id) : std::string("wayland")) + "\t" + w->title() + "\n";
            }
            s.commandResult = out.empty() ? "0\n" : out;
        };
    };
    f["focusleft"] = [](const std::string &) -> Fn { return [](Server &s, CmdContext &) { s.focusDirection(-1, 0); }; };
    f["focusright"] = [](const std::string &) -> Fn { return [](Server &s, CmdContext &) { s.focusDirection(1, 0); }; };
    f["focusup"] = [](const std::string &) -> Fn { return [](Server &s, CmdContext &) { s.focusDirection(0, -1); }; };
    f["focusdown"] = [](const std::string &) -> Fn { return [](Server &s, CmdContext &) { s.focusDirection(0, 1); }; };
    // Attach (pattern): all clients that match go into one tab group, like
    // fluxbox' AttachCmd: in focus order, the first match's window keeps
    // the others; with fewer than two matches nothing changes. (fluxbox
    // moves the active client of a matching client's window; here the
    // matching client itself.)
    f["attach"] = [](const std::string &a) -> Fn {
        return [a](Server &s, CmdContext &) {
            ClientPattern pat(a);
            // the clients in focus order: the windows most recently focused
            // first, in each its active tab first
            std::vector<Window *> order;
            for (Window *w : s.focusOrder)
                if (std::find(s.windows.begin(), s.windows.end(), w) != s.windows.end())
                    order.push_back(w);
            for (Window *w : s.windows)
                if (std::find(order.begin(), order.end(), w) == order.end())
                    order.push_back(w);
            std::vector<Client *> matches;
            for (Window *w : order) {
                std::vector<Client *> cs(w->clients.begin(), w->clients.end());
                auto it = std::find(cs.begin(), cs.end(), w->active());
                if (it != cs.end())
                    std::rotate(cs.begin(), it, it + 1);
                for (Client *c : cs)
                    if (w->tabbable && pat.matches(w, c)) // apps [Tab] {no}: not
                        matches.push_back(c);
            }
            if (matches.size() < 2)
                return;
            Window *group = matches.front()->window;
            for (Client *c : matches)
                if (c->window && c->window != group)
                    group->attachClient(c, false); // deletes c's old window once empty
        };
    };

    // --- toolbar ------------------------------------------------------------------------
    f["toggletoolbarvisible"] = [](const std::string &) -> Fn {
        return [](Server &s, CmdContext &) {
            if (s.toolbar)
                s.toolbar->toggleVisible();
        };
    };
    f["toggletoolbarabove"] = [](const std::string &) -> Fn {
        return [](Server &s, CmdContext &) {
            if (s.toolbar)
                s.toolbar->toggleAbove();
        };
    };
    // Wayland only: start the lock screen (session.lockCommand)
    f["lockscreen"] = [](const std::string &) -> Fn {
        return [](Server &s, CmdContext &) { s.lockScreen("LockScreen"); };
    };
    f["toggleslitabove"] = f["toggleslitbarabove"] = [](const std::string &) -> Fn {
        return [](Server &s, CmdContext &) {
            if (s.slit)
                s.slit->toggleAbove();
        };
    };
    f["toggleslithidden"] = [](const std::string &) -> Fn {
        return [](Server &s, CmdContext &) {
            if (s.slit)
                s.slit->toggleHidden();
        };
    };

    // --- window commands --------------------------------------------------------------
    auto win = [](std::function<void(Server &, Window *, CmdContext &)> fn) {
        return [fn](const std::string &) -> Fn { return onWindow(fn); };
    };
    f["minimize"] = f["iconify"] = f["minimizewindow"] =
        win([](Server &, Window *w, CmdContext &) { w->iconify(); });
    f["maximize"] = f["maximizewindow"] = win([](Server &, Window *w, CmdContext &) { w->maximize(true, true); });
    f["maximizehorizontal"] = win([](Server &, Window *w, CmdContext &) { w->maximize(true, false); });
    f["maximizevertical"] = win([](Server &, Window *w, CmdContext &) { w->maximize(false, true); });
    f["fullscreen"] = win([](Server &, Window *w, CmdContext &) { w->setFullscreen(!w->fullscreen); });
    f["shade"] = f["shadewindow"] = win([](Server &, Window *w, CmdContext &) { w->setShaded(!w->shaded); });
    f["shadeon"] = win([](Server &, Window *w, CmdContext &) { w->setShaded(true); });
    f["shadeoff"] = win([](Server &, Window *w, CmdContext &) { w->setShaded(false); });
    f["stick"] = f["stickwindow"] = win([](Server &, Window *w, CmdContext &) { w->setSticky(!w->sticky); });
    f["raise"] = win([](Server &, Window *w, CmdContext &) { w->raise(); });
    f["lower"] = win([](Server &, Window *w, CmdContext &) { w->lower(); });
    // RaiseLayer [N] / LowerLayer [N]: N in fluxbox' layer numbers (default
    // 2, one named layer; fluxbox' layers are 2 apart). Ours are only the
    // named ones: N goes to the named layer it reaches or passes (1 and 2
    // one layer, 3 and 4 two), so RaiseLayer 1 is still above the old one
    auto changeLayer = [](int dir) {
        return [dir](const std::string &a) -> Fn {
            int n = argInt(a, 0, 2) * dir;
            int steps = n >= 0 ? (n + 1) / 2 : -((1 - n) / 2);
            return onWindow([steps](Server &, Window *w, CmdContext &) {
                int l = std::clamp(static_cast<int>(w->layer) + steps, 0, static_cast<int>(Layer::Count) - 1);
                if (l != static_cast<int>(w->layer))
                    w->setLayer(static_cast<Layer>(l));
            });
        };
    };
    f["raiselayer"] = changeLayer(-1);
    f["lowerlayer"] = changeLayer(1);
    f["setlayer"] = [](const std::string &a) -> Fn {
        return onWindow([a](Server &, Window *w, CmdContext &) {
            Layer l;
            if (parseLayer(a, l))
                w->setLayer(l);
            else if (auto n = toInt(a))
                w->setLayer(layerFromFluxboxNumber(*n));
        });
    };
    f["close"] = win([](Server &, Window *w, CmdContext &ctx) {
        if (ctx.client && w->indexOf(ctx.client) >= 0)
            ctx.client->sendClose();
        else
            w->close();
    });
    f["kill"] = f["killwindow"] = win([](Server &, Window *w, CmdContext &) { w->kill(); });
    // Focus / Activate [pattern]: with a pattern the first window in the
    // focus list that matches (GoToWindow 1 pattern, as fluxbox'
    // parseFocusCmd), else the window the command is for
    auto focusCmd = [gotoWindow = f["gotowindow"]](bool raise) {
        return [gotoWindow, raise](const std::string &a) -> Fn {
            if (!ClientPattern(a).empty())
                return gotoWindow("1 " + a);
            return onWindow([raise](Server &s, Window *w, CmdContext &) {
                if (w->minimized)
                    w->deiconify(true);
                else
                    s.focusWindow(w, raise);
            });
        };
    };
    f["focus"] = focusCmd(false);
    f["activate"] = focusCmd(true);
    f["toggledecor"] = win([](Server &, Window *w, CmdContext &) { w->toggleDecor(); });
    f["setdecor"] = [](const std::string &a) -> Fn {
        return onWindow([a](Server &, Window *w, CmdContext &) { w->setDeco(parseDeco(a, w->deco)); });
    };
    f["setalpha"] = [](const std::string &a) -> Fn {
        return onWindow([a](Server &s, Window *w, CmdContext &) {
            auto parts = splitWs(a);
            if (parts.empty()) {
                // like fluxbox: back to the configured default
                w->customAlpha = false;
                w->setAlpha(s.config.scrInt("window.focus.alpha", 255), s.config.scrInt("window.unfocus.alpha", 255));
                return;
            }
            auto [fa, frel] = relInt(parts[0]);
            int nf = frel ? w->focusAlpha + fa : fa;
            int nu = nf;
            if (parts.size() > 1) {
                auto [ua, urel] = relInt(parts[1]);
                nu = urel ? w->unfocusAlpha + ua : ua;
            } else if (frel) {
                nu = w->unfocusAlpha + fa;
            }
            w->setAlpha(nf, nu);
            w->customAlpha = true;
        });
    };
    f["settitle"] = [](const std::string &a) -> Fn {
        return onWindow([a](Server &s, Window *w, CmdContext &) {
            w->titleOverride = a;
            w->redraw();
            s.notifyWindowChanged(w);
        });
    };
    f["move"] = [](const std::string &a) -> Fn {
        int dx = argInt(a, 0, 0), dy = argInt(a, 1, 0);
        return onWindow([dx, dy](Server &, Window *w, CmdContext &) { w->move(w->x + dx, w->y + dy); });
    };
    f["moveright"] = [](const std::string &a) -> Fn {
        int d = argInt(a, 0, 0);
        return onWindow([d](Server &, Window *w, CmdContext &) { w->move(w->x + d, w->y); });
    };
    f["moveleft"] = [](const std::string &a) -> Fn {
        int d = argInt(a, 0, 0);
        return onWindow([d](Server &, Window *w, CmdContext &) { w->move(w->x - d, w->y); });
    };
    f["moveup"] = [](const std::string &a) -> Fn {
        int d = argInt(a, 0, 0);
        return onWindow([d](Server &, Window *w, CmdContext &) { w->move(w->x, w->y - d); });
    };
    f["movedown"] = [](const std::string &a) -> Fn {
        int d = argInt(a, 0, 0);
        return onWindow([d](Server &, Window *w, CmdContext &) { w->move(w->x, w->y + d); });
    };
    f["moveto"] = [](const std::string &a) -> Fn {
        return onWindow([a](Server &s, Window *w, CmdContext &) {
            auto parts = splitWs(a);
            Output *o = s.outputForWindow(w);
            if (!o || parts.size() < 2)
                return;
            wlr_box area = s.usableArea(o);
            std::string anchor = parts.size() > 2 ? toLower(parts[2]) : "upperleft";
            int fw = w->frameWidth(), fh = w->frameHeight();
            auto val = [](const std::string &v, int ref, int cur, bool &keep) {
                keep = v == "*";
                if (keep)
                    return cur;
                if (!v.empty() && v.back() == '%')
                    return static_cast<int>(toDouble(v.substr(0, v.size() - 1)).value_or(0) * ref / 100);
                return toInt(v).value_or(0);
            };
            bool kx, ky;
            int px = val(parts[0], area.width, w->x - area.x, kx);
            int py = val(parts[1], area.height, w->y - area.y, ky);
            int nx = area.x + px, ny = area.y + py;
            if (anchor.find("right") != std::string::npos)
                nx = area.x + area.width - fw - px;
            if (anchor.find("lower") != std::string::npos || anchor.find("bottom") != std::string::npos)
                ny = area.y + area.height - fh - py;
            if (anchor == "center" || anchor == "wincenter") {
                nx = area.x + px - fw / 2;
                ny = area.y + py - fh / 2;
            }
            w->move(kx ? w->x : nx, ky ? w->y : ny);
        });
    };
    f["resize"] = [](const std::string &a) -> Fn {
        int dw = argInt(a, 0, 0), dh = argInt(a, 1, 0);
        return onWindow([dw, dh](Server &, Window *w, CmdContext &) {
            int nw = w->w + dw, nh = w->h + dh;
            w->applySizeHints(nw, nh);
            w->resizeClient(nw, nh);
        });
    };
    f["resizehorizontal"] = [](const std::string &a) -> Fn {
        int d = argInt(a, 0, 0);
        return onWindow([d](Server &, Window *w, CmdContext &) {
            int nw = w->w + d, nh = w->h;
            w->applySizeHints(nw, nh);
            w->resizeClient(nw, nh);
        });
    };
    f["resizevertical"] = [](const std::string &a) -> Fn {
        int d = argInt(a, 0, 0);
        return onWindow([d](Server &, Window *w, CmdContext &) {
            int nw = w->w, nh = w->h + d;
            w->applySizeHints(nw, nh);
            w->resizeClient(nw, nh);
        });
    };
    f["resizeto"] = [](const std::string &a) -> Fn {
        return onWindow([a](Server &s, Window *w, CmdContext &) {
            auto parts = splitWs(a);
            if (parts.size() < 2)
                return;
            Output *o = s.outputForWindow(w);
            wlr_box area = o ? s.usableArea(o) : wlr_box{0, 0, 1920, 1080};
            auto val = [](const std::string &v, int ref, int cur) {
                if (v == "*")
                    return cur;
                if (!v.empty() && v.back() == '%')
                    return static_cast<int>(toDouble(v.substr(0, v.size() - 1)).value_or(0) * ref / 100);
                return toInt(v).value_or(cur);
            };
            int fw = val(parts[0], area.width, w->frameWidth());
            int fh = val(parts[1], area.height, w->frameHeight());
            int nw = fw - w->frame->left - w->frame->right, nh = fh - w->frame->top - w->frame->bottom;
            w->applySizeHints(nw, nh);
            w->resizeClient(nw, nh);
        });
    };
    f["sendtoworkspace"] = [](const std::string &a) -> Fn {
        int n = argInt(a, 0, 1);
        return onWindow([n](Server &s, Window *w, CmdContext &) { s.sendToWorkspace(w, n - 1, false); });
    };
    f["taketoworkspace"] = [](const std::string &a) -> Fn {
        int n = argInt(a, 0, 1);
        return onWindow([n](Server &s, Window *w, CmdContext &) { s.sendToWorkspace(w, n - 1, true); });
    };
    auto sendRel = [](int dir, bool follow) {
        return [dir, follow](const std::string &a) -> Fn {
            int n = argInt(a, 0, 1);
            return onWindow([dir, follow, n](Server &s, Window *w, CmdContext &) {
                int c = s.workspaceCount;
                int ws = ((w->workspace + dir * (n == 0 ? 1 : n)) % c + c) % c;
                s.sendToWorkspace(w, ws, follow);
            });
        };
    };
    f["sendtonextworkspace"] = sendRel(1, false);
    f["sendtoprevworkspace"] = sendRel(-1, false);
    f["taketonextworkspace"] = sendRel(1, true);
    f["taketoprevworkspace"] = sendRel(-1, true);
    auto toHead = [](int rel) {
        return [rel](const std::string &a) -> Fn {
            int n = argInt(a, 0, 1);
            return onWindow([rel, n](Server &s, Window *w, CmdContext &) {
                int count = static_cast<int>(s.outputs.size());
                if (count == 0)
                    return;
                Output *from = s.outputForWindow(w);
                int idx = rel == 0 ? n - 1 : ((s.outputIndex(from) + rel) % count + count) % count;
                Output *to = s.outputByIndex(idx);
                if (!to || !from || to == from)
                    return;
                wlr_box fa = s.usableArea(from), ta = s.usableArea(to);
                bool mh = w->maxH, mv = w->maxV;
                if (mh || mv)
                    w->setMaximized(false, false);
                int nx = ta.x + (w->x - fa.x) * ta.width / std::max(1, fa.width);
                int ny = ta.y + (w->y - fa.y) * ta.height / std::max(1, fa.height);
                w->move(nx, ny);
                w->ensureOnScreen();
                if (mh || mv)
                    w->setMaximized(mh, mv);
            });
        };
    };
    f["sethead"] = toHead(0);
    f["sendtonexthead"] = toHead(1);
    f["sendtoprevhead"] = toHead(-1);
    f["startmoving"] = win([](Server &s, Window *w, CmdContext &) { s.beginMove(w); });
    f["startresizing"] = [](const std::string &a) -> Fn {
        return onWindow([a](Server &s, Window *w, CmdContext &ctx) {
            uint32_t edges = trim(a).empty() && ctx.edges ? ctx.edges : parseResizeCorner(a, w, ctx.x, ctx.y);
            s.beginResize(w, edges);
        });
    };
    f["starttabbing"] = win([](Server &s, Window *w, CmdContext &ctx) {
        s.beginTabbing(w, ctx.client ? ctx.client : w->active());
    });
    f["nexttab"] = win([](Server &, Window *w, CmdContext &) { w->nextTab(1); });
    f["prevtab"] = win([](Server &, Window *w, CmdContext &) { w->nextTab(-1); });
    f["tab"] = [](const std::string &a) -> Fn {
        int n = argInt(a, 0, 1);
        return onWindow([n](Server &, Window *w, CmdContext &) {
            int idx = n > 0 ? n - 1 : static_cast<int>(w->clients.size()) + n;
            w->activateTab(idx);
        });
    };
    f["movetableft"] = win([](Server &, Window *w, CmdContext &) { w->moveTab(-1); });
    f["movetabright"] = win([](Server &, Window *w, CmdContext &) { w->moveTab(1); });
    f["activatetab"] = win([](Server &, Window *w, CmdContext &ctx) {
        if (ctx.client && w->indexOf(ctx.client) >= 0)
            w->activateClient(ctx.client);
    });
    f["detachclient"] = win([](Server &, Window *w, CmdContext &ctx) {
        Client *c = ctx.client && w->indexOf(ctx.client) >= 0 ? ctx.client : w->active();
        if (c)
            w->detachClient(c);
    });

    // text input dialogs (TextDialog)
    f["rundialog"] = [](const std::string &) -> Fn { return [](Server &s, CmdContext &) { openRunDialog(s); }; };
    f["commanddialog"] = [](const std::string &) -> Fn {
        return [](Server &s, CmdContext &) { openCommandDialog(s); };
    };
    f["settitledialog"] = win([](Server &s, Window *w, CmdContext &) { openSetTitleDialog(s, w); });
    f["setworkspacenamedialog"] = [](const std::string &) -> Fn {
        return [](Server &s, CmdContext &) { openWorkspaceNameDialog(s); };
    };
    // SetFocusProtection gain|refuse|deny|lock|none (combined): the window's [FocusProtection]
    f["setfocusprotection"] = [](const std::string &a) -> Fn {
        unsigned bits = parseFocusProtection(a);
        return onWindow([bits](Server &, Window *w, CmdContext &) { w->focusProtection = bits; });
    };
    f["setresourcevaluedialog"] = [](const std::string &) -> Fn {
        return [](Server &s, CmdContext &) { openResourceDialog(s); };
    };

    // not available yet
    for (const char *n : {"markwindow", "gotomarkedwindow", "relabelbutton",
                          "setxprop"}) {
        std::string name = n;
        f[name] = [name](const std::string &) -> Fn {
            return [name](Server &, CmdContext &) {
                wlr_log(WLR_INFO, "command '%s' is not supported on wayland yet", name.c_str());
            };
        };
    }
    return f;
}

} // namespace

std::vector<std::string> commandNames() {
    std::vector<std::string> out;
    for (const auto &[name, f] : factories())
        out.push_back(name);
    for (const char *s : {"macrocmd", "togglecmd", "if", "delay", "foreach", "map"})
        out.push_back(s);
    std::sort(out.begin(), out.end());
    return out;
}

bool isKnownCommand(const std::string &name) {
    static const char *special[] = {"macrocmd", "togglecmd", "if", "cond", "delay", "foreach", "map"};
    for (const char *s : special)
        if (name == s)
            return true;
    return factories().count(name) > 0;
}

std::unique_ptr<Command> buildCommand(Server &s, const ParsedCommand &pc) {
    if (pc.name == "macrocmd") {
        auto m = std::make_unique<MacroCommand>();
        for (const auto &c : pc.children)
            m->cmds.push_back(buildCommand(s, c));
        return m;
    }
    if (pc.name == "togglecmd") {
        auto m = std::make_unique<ToggleCommand>();
        for (const auto &c : pc.children)
            m->cmds.push_back(buildCommand(s, c));
        return m;
    }
    if (pc.name == "if" || pc.name == "cond") {
        auto m = std::make_unique<IfCommand>();
        if (!pc.children.empty())
            m->cond = buildCondition(s, pc.children[0]);
        if (pc.children.size() > 1 && !pc.children[1].name.empty())
            m->then_ = buildCommand(s, pc.children[1]);
        if (pc.children.size() > 2 && !pc.children[2].name.empty())
            m->else_ = buildCommand(s, pc.children[2]);
        return m;
    }
    if (pc.name == "delay") {
        auto m = std::make_unique<DelayCommand>();
        if (!pc.children.empty())
            m->cmd = buildCommand(s, pc.children[0]);
        // fluxbox' Delay takes microseconds
        if (auto us = toInt(pc.args))
            m->ms = std::max(1, *us / 1000);
        return m;
    }
    if (pc.name == "foreach" || pc.name == "map") {
        auto m = std::make_unique<ForEachCommand>();
        if (!pc.children.empty())
            m->cmd = buildCommand(s, pc.children[0]);
        if (pc.children.size() > 1)
            m->cond = buildCondition(s, pc.children[1]);
        return m;
    }
    auto &f = factories();
    auto it = f.find(pc.name);
    if (it == f.end()) {
        wlr_log(WLR_ERROR, "unknown command '%s'", pc.name.c_str());
        return nullptr;
    }
    // level changes repeat while their key is held
    bool repeat = pc.name == "setvolume" || pc.name == "setbrightness";
    return std::make_unique<FnCommand>(it->second(pc.args), repeat);
}

} // namespace fbwl
