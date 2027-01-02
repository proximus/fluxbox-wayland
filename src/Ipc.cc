// Ipc.cc - fluxbox-remote over a unix socket.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Ipc.hh"
#include "Corners.hh"
#include "LevelOsd.hh"

#include "Clipboard.hh"
#include "FocusProtection.hh"
#include "Tooltip.hh"
#include "Client.hh"
#include "Menu.hh"
#include "Logind.hh"
#include "Slit.hh"
#include "TextDialog.hh"
#include "Toolbar.hh"
#include "Output.hh"
#include "OutputModes.hh"
#include "Tray.hh"
#include "Audio.hh"
#include "Server.hh"
#include "VolumeSlider.hh"
#include "StringUtil.hh"
#include "Window.hh"

#include <algorithm>
#include <fcntl.h>
#include <functional>
#include <sstream>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace fbwl {

namespace {
struct Conn {
    Ipc *ipc;
    int fd;
    wl_event_source *src;
    std::string buf;
};
} // namespace

Ipc::~Ipc() {
    if (m_source)
        wl_event_source_remove(m_source);
    if (m_fd >= 0)
        close(m_fd);
    if (!m_path.empty())
        unlink(m_path.c_str());
}

bool Ipc::start(const std::string &path) {
    m_fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (m_fd < 0)
        return false;
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (path.size() >= sizeof(addr.sun_path))
        return false;
    strcpy(addr.sun_path, path.c_str());
    unlink(path.c_str());
    if (bind(m_fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) < 0 || listen(m_fd, 8) < 0) {
        close(m_fd);
        m_fd = -1;
        return false;
    }
    m_path = path;
    m_source = wl_event_loop_add_fd(m_server.loop, m_fd, WL_EVENT_READABLE, &Ipc::onAccept, this);
    return true;
}

int Ipc::onAccept(int fd, uint32_t, void *data) {
    auto *self = static_cast<Ipc *>(data);
    int c = accept4(fd, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
    if (c < 0)
        return 0;
    auto *conn = new Conn{self, c, nullptr, {}};
    conn->src = wl_event_loop_add_fd(self->m_server.loop, c, WL_EVENT_READABLE, &Ipc::onReadable, conn);
    return 0;
}

int Ipc::onReadable(int fd, uint32_t mask, void *data) {
    auto *conn = static_cast<Conn *>(data);
    char buf[4096];
    bool done = (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) != 0;
    while (true) {
        ssize_t n = read(fd, buf, sizeof buf);
        if (n > 0) {
            conn->buf.append(buf, static_cast<size_t>(n));
            if (conn->buf.size() > 65536)
                done = true;
            continue;
        }
        if (n == 0)
            done = true;
        break;
    }
    size_t nl = conn->buf.find('\n');
    if (nl != std::string::npos || done) {
        std::string line = trim(conn->buf.substr(0, nl));
        std::string reply = line.empty() ? std::string() : conn->ipc->handle(line);
        if (!reply.empty() && reply.back() != '\n')
            reply += '\n';
        // best effort, replies are small
        const char *p = reply.data();
        size_t left = reply.size();
        int flags = fcntl(fd, F_GETFL);
        fcntl(fd, F_SETFL, flags & ~O_NONBLOCK);
        while (left > 0) {
            ssize_t w = write(fd, p, left);
            if (w <= 0)
                break;
            p += w;
            left -= static_cast<size_t>(w);
        }
        wl_event_source_remove(conn->src);
        close(fd);
        delete conn;
    }
    return 0;
}

std::string Ipc::handle(const std::string &line) {
    Server &s = m_server;
    std::string cmd = toLower(splitWs(line)[0]);
    if (cmd == "_ping")
        return "pong";
    if (cmd == "_windows") {
        std::ostringstream o;
        int id = 0;
        for (Window *w : s.windows) {
            Client *c = w->active();
            o << id++ << "\tws=" << (w->sticky ? -1 : w->workspace + 1) << "\tfocused=" << (w == s.focused)
              << "\tmin=" << w->minimized << "\tmax=" << w->isMaximized() << "\tfull=" << w->fullscreen
              << "\tshaded=" << w->shaded << "\ttabs=" << w->clients.size() << "\tlayer=" << layerName(w->layer)
              << "\tgeom=" << w->x << "," << w->y << "," << w->frameWidth() << "x" << w->frameHeight()
              << "\tclient=" << w->w << "x" << w->h << "\tkind=" << (c && c->kind() == Client::Kind::Xwayland ? "x11" : "wayland")
              << "\tapp=" << (c ? c->appId() : "") << "\ttitle=" << w->title()
              << "\ticon=" << (c ? c->iconSource() : "none") << "\turgent=" << w->urgent
              << "\tflash=" << w->flashOn() << "\tprotect=" << focusProtectionName(w->focusProtection)
              << "\ttearing=" << s.tearingHint(c) << "\ttabtitles=";
            for (size_t i = 0; i < w->clients.size(); ++i)
                o << (i ? "|" : "") << w->clients[i]->displayTitle();
            // its tabs that have not answered every size they were sent, the
            // shown one also until it has drawn it (a hidden one draws only
            // while its window is shown: not waited for)
            int configuring = 0;
            for (Client *t : w->clients)
                configuring += t == c ? t->configureNotDrawn() : t->configurePending();
            o << "\tconfiguring=" << configuring << "\tcontent=" << s.contentType(c)
              << "\tcorners=" << roundCornersRuleText(w->roundCorners(), w->roundRadius())
              << "\tparent=" << (w->transientParent() ? w->transientParent()->title() : "") << "\n";
        }
        return o.str();
    }
    if (cmd == "_workspace") {
        std::ostringstream o;
        o << "current=" << s.currentWorkspace + 1 << "\tcount=" << s.workspaceCount;
        if (s.toolbar)
            o << "\tattention=" << s.toolbar->attentionElsewhere().size()
              << "\tflash=" << (s.toolbar->workspaceFlashOn() ? 1 : 0);
        o << "\n";
        for (int i = 0; i < s.workspaceCount; ++i)
            o << i + 1 << "\t" << s.workspaceName(i) << "\n";
        return o.str();
    }
    if (cmd == "_outputs") {
        std::ostringstream o;
        for (Output *out : s.outputs) {
            wlr_box u = s.usableArea(out);
            o << out->name() << "\t" << out->box.x << "," << out->box.y << "," << out->box.width << "x"
              << out->box.height << "\tscale=" << out->wlr->scale << "\tusable=" << u.x << "," << u.y << ","
              << u.width << "x" << u.height << "\tpower=" << (out->wlr->enabled ? "on" : "off")
              << "\tmonitor=" << Server::outputId(out->wlr)
              << "\ttransform=" << transformName(out->wlr->transform) << "\tvrr="
              << (out->wlr->adaptive_sync_status == WLR_OUTPUT_ADAPTIVE_SYNC_ENABLED ? 1 : 0)
              << "\tvrrmode=" << adaptiveSyncSettingValue(s.adaptiveSyncMode(out->name()))
              << "\tvrrwant=" << (s.adaptiveSyncPlan(out).enabled ? 1 : 0)
              << "\tvrrsteady=" << (s.adaptiveSyncPlan(out).steady ? 1 : 0) << "\tframes=" << out->frames << "\trepeats=" << out->repeats << "\tdeferred=" << out->deferred
              << "\ttearing=" << (out->lastTearing ? 1 : 0) << "\tpresents=" << out->refresh.presents()
              << "\tlate=" << out->refresh.lateRendered() << "/" << out->refresh.lateRepeats()
              << "\tmaxgap=" << out->refresh.maxGapNs() / 1000 << "\thdr=" << (out->hdrOn() ? 1 : 0)
              << "\thdrwant=" << (s.hdrWanted(out->name()) ? 1 : 0)
              << "\thdrcan=" << (out->hdrMonitorCan() ? 1 : 0)
              << "\thdrrenderer=" << (out->hdrRendererCan() ? 1 : 0) << "\n";
        }
        return o.str();
    }
    if (cmd == "_stack") {
        // _stack: visible windows from top to bottom, as ids of _windows
        std::ostringstream o;
        for (Window *w : s.stackingOrder()) {
            auto it = std::find(s.windows.begin(), s.windows.end(), w);
            o << (it - s.windows.begin()) << "\n";
        }
        return o.str();
    }
    if (cmd == "_buttons") {
        // _buttons <id>: titlebar buttons of window <id> (as in _windows) in
        // layout coordinates, for tests and scripts
        auto parts = splitWs(line);
        int id = parts.size() > 1 ? toInt(parts[1]).value_or(-1) : -1;
        if (id < 0 || id >= static_cast<int>(s.windows.size()))
            return "error: no such window";
        Window *w = s.windows[id];
        static const char *names[] = {"Close", "Maximize", "Minimize", "Shade", "Stick", "MenuIcon", "LHalf", "RHalf"};
        std::ostringstream o;
        int bw = w->frame->borderWidth;
        int bev = s.theme.window.bevelWidth;
        for (const auto &b : w->frame->buttons)
            o << names[static_cast<int>(b.type)] << "\t" << w->x + bw + b.x << "," << w->y + bw + bev << ","
              << w->frame->buttonSize << "x" << w->frame->buttonSize << "\n";
        return o.str();
    }
    if (cmd == "_menutree") {
        // the root menu as built from the menu file: one item per line,
        // indented by depth; menus filled when opened show "(dynamic)"
        std::ostringstream os;
        std::function<void(const Menu &, int)> dump = [&](const Menu &m, int depth) {
            if (m.populate) {
                if (m.visible()) {
                    os << std::string(depth * 2, ' ') << "(dynamic)\n";
                    return;
                }
                // fill it like opening it would
                Menu &mm = const_cast<Menu &>(m);
                mm.items.clear();
                mm.populate(mm);
            }
            for (const auto &it : m.items) {
                os << std::string(depth * 2, ' ');
                switch (it->kind) {
                case MenuItem::Kind::Separator: os << "--\n"; break;
                case MenuItem::Kind::Submenu:
                    os << it->label << "/\n";
                    if (it->submenu)
                        dump(*it->submenu, depth + 1);
                    break;
                default: os << it->label << "\n"; break;
                }
            }
        };
        if (s.rootMenu)
            dump(*s.rootMenu, 0);
        return os.str();
    }
    if (cmd == "_traymenu") {
        // the open (or last) menu of a tray item, like _menutree
        if (!s.trayMenu)
            return std::string();
        std::ostringstream os;
        std::function<void(const Menu &, int)> dump = [&](const Menu &m, int depth) {
            for (const auto &it : m.items) {
                os << std::string(depth * 2, ' ');
                switch (it->kind) {
                case MenuItem::Kind::Separator: os << "--\n"; break;
                case MenuItem::Kind::Submenu:
                    os << it->label << "/\n";
                    if (it->submenu)
                        dump(*it->submenu, depth + 1);
                    break;
                default:
                    os << it->label << (it->enabled ? "" : " (disabled)") << (it->selected && it->selected() ? " [x]" : "")
                       << "\n";
                    break;
                }
            }
        };
        dump(*s.trayMenu, 0);
        return os.str();
    }
    if (cmd == "_headless") {
        // tests: plug in or unplug a virtual monitor, like a hotplug or a
        // DisplayPort monitor gone while a text console has it. Only with
        // the headless backend.
        //   _headless add WxH | _headless remove NAME
        auto parts = splitWs(line);
        wlr_backend *hb = nullptr;
        auto find = [](wlr_backend *b, void *d) {
            if (wlr_backend_is_headless(b))
                *static_cast<wlr_backend **>(d) = b;
        };
        if (wlr_backend_is_multi(s.backend))
            wlr_multi_for_each_backend(s.backend, find, &hb);
        else if (wlr_backend_is_headless(s.backend))
            hb = s.backend;
        if (!hb)
            return "error: not the headless backend";
        if (parts.size() >= 3 && toLower(parts[1]) == "add") {
            int w = 0, h = 0;
            if (sscanf(parts[2].c_str(), "%dx%d", &w, &h) != 2 || w <= 0 || h <= 0 || w > 8192 || h > 8192)
                return "error: size";
            wlr_output *o = wlr_headless_add_output(hb, static_cast<unsigned>(w), static_cast<unsigned>(h));
            return o ? std::string("added ") + o->name : "error: not added";
        }
        if (parts.size() >= 3 && toLower(parts[1]) == "remove") {
            for (Output *o : s.outputs)
                if (o->name() == parts[2]) {
                    wlr_output_destroy(o->wlr);
                    return "removed";
                }
            return "error: no such output";
        }
        return "error: _headless add WxH | remove NAME";
    }
    if (cmd == "_input") {
        // _input: the keyboard settings as resolved now, then each keyboard
        // (virtual ones keep their own keymap) and pointer with what it got
        return s.describeInput();
    }
    if (cmd == "_lock") {
        // _lock: locked, a lock screen running, shown on every monitor, how
        // often the lock command was started, the sleep inhibitor
        std::ostringstream o;
        o << "locked=" << s.locked << "\tlocker=" << s.lockerRunning() << "\tshown=" << s.lockShownOnAllOutputs()
          << "\tstarts=" << s.lockStarts << "\tinhibitor=" << (s.logind && s.logind->holdingInhibitor())
          << "\tsleeping=" << (s.logind && s.logind->sleeping()) << "\n";
        return o.str();
    }
    if (cmd == "_cursor") {
        // _cursor: what the cursor shows (an xcursor name, client, none) and
        // where the pointer is: a lock surface, another surface, nothing
        wlr_surface *f = s.seat->pointer_state.focused_surface;
        const char *focus = !f ? "none"
                            : wlr_session_lock_surface_v1_try_from_wlr_surface(wlr_surface_get_root_surface(f))
                                ? "lock"
                                : "surface";
        return "image=" + s.cursorShows + "\tfocus=" + focus + "\n";
    }
    if (cmd == "_tabdrag") {
        // _tabdrag: while a tab is dragged (StartTabbing) where it would go,
        // the outline shown, whether the dragged tab is shown
        return s.describeTabDrag();
    }
    if (cmd == "_tooltip") {
        // _tooltip: shown or not (pending: waiting for tooltipDelay), its text and place
        return s.tooltip ? s.tooltip->describe() : std::string("off\n");
    }
    if (cmd == "_clipboard") {
        // _clipboard: who has the clipboard and the primary selection (none,
        // program, kept: the compositor's copy; +reading while it reads one),
        // the types kept and their bytes
        return (s.clipboard ? s.clipboard->describe() : std::string("off")) + "\n";
    }
    if (cmd == "_dialog") {
        // _dialog: the open text dialog (its title, text, cursor, prompt, the
        // hint while it shows, position) or "closed"
        if (!s.dialog)
            return "closed\n";
        return "open\ttitle=" + s.dialog->title() + "\ttext=" + s.dialog->edit().text() +
               "\tcursor=" + std::to_string(s.dialog->edit().cursor()) + "\tprompt=" + s.dialog->prompt() +
               "\thint=" + (s.dialog->hintShown() ? s.dialog->hint() : std::string()) +
               "\tx=" + std::to_string(s.dialog->x()) + "\ty=" + std::to_string(s.dialog->y()) + "\n";
    }
    if (cmd == "_logindlock") {
        // tests: what logind's Lock signal (loginctl lock-session) does.
        // Only with the headless backend.
        bool headless = false;
        auto find = [](wlr_backend *b, void *d) {
            if (wlr_backend_is_headless(b))
                *static_cast<bool *>(d) = true;
        };
        if (wlr_backend_is_multi(s.backend))
            wlr_multi_for_each_backend(s.backend, find, &headless);
        if (!headless || !s.logind)
            return "error: _logindlock (headless backend only)";
        s.logind->lockRequested();
        return "ok";
    }
    if (cmd == "_sleep") {
        // tests: what logind's PrepareForSleep does (_sleep 1: going to
        // sleep, _sleep 0: woken up). Only with the headless backend.
        auto parts = splitWs(line);
        bool headless = false;
        auto find = [](wlr_backend *b, void *d) {
            if (wlr_backend_is_headless(b))
                *static_cast<bool *>(d) = true;
        };
        if (wlr_backend_is_multi(s.backend))
            wlr_multi_for_each_backend(s.backend, find, &headless);
        if (!headless || !s.logind || parts.size() < 2)
            return "error: _sleep 1|0 (headless backend only)";
        s.logind->prepareForSleep(parts[1] == "1");
        return "ok";
    }
    if (cmd == "_slit") {
        // _slit: the slit (placement, layer, hidden, geometry), then each
        // dock app: name and x,y,WxH
        return s.slit ? s.slit->describe() : "visible=0\n";
    }
    if (cmd == "_volumeslider") {
        // _volumeslider: the volume tool's slider, its level, where its bar
        // and speaker are
        return s.volumeSlider ? s.volumeSlider->describe() : std::string("shown=0\n");
    }
    if (cmd == "_audio") {
        // _audio: the sound as the compositor knows it (Audio::describe)
        return s.audio ? s.audio->describe() : std::string("connected=0\n");
    }
    if (cmd == "_reloads") {
        // _reloads: how often everything or the style was read again
        // (Reconfigure, Restart, SetStyle), counted when it is done
        return std::to_string(s.reloads) + "\n";
    }
    if (cmd == "_osd") {
        // _osd: the level shown for the volume and brightness keys
        return s.levelOsd ? s.levelOsd->describe() : std::string("shown=0\n");
    }
    if (cmd == "_toolbar") {
        // _toolbar: where it is and how dark (dimming: 0 = as usual, 1 = black)
        if (!s.toolbar || !s.toolbar->visible())
            return "visible=0\n";
        wlr_box b = s.toolbar->box();
        char dim[64];
        snprintf(dim, sizeof dim, "dim=%.2f\ttarget=%.2f", s.toolbar->dim(), s.toolbar->dimTarget());
        std::ostringstream o;
        o << "visible=1\tgeom=" << b.x << "," << b.y << "," << b.width << "x" << b.height << "\t" << dim
          << "\traised=" << (s.toolbar->raised() ? 1 : 0) << "\tdraws=" << s.toolbar->draws()
          << "\tvertical=" << (s.toolbar->vertical() ? 1 : 0) << "\ttools=" << s.toolbar->describeTools();
        if (std::string f = s.toolbar->fpsText(); !f.empty())
            o << "\tfps=" << f;
        if (!s.toolbar->clockShown().empty())
            o << "\tclockcut=" << (s.toolbar->clockCut() ? 1 : 0);
        int vx = 0, vw = 0;
        if (s.toolbar->volumeToolBox(vx, vw))
            o << "\tvolume=" << s.toolbar->volumeText() << "\tvolumeicon=" << s.toolbar->volumeIconName()
              << "\tvolumetool=" << vx << "," << vw;
        o << "\n";
        return o.str();
    }
    if (cmd == "_iconbar") {
        // _iconbar: the iconbar's buttons in order: title, focused, min, x, w
        return s.toolbar ? s.toolbar->describeIconbar() : std::string();
    }
    if (cmd == "_trayicons") {
        // _trayicons: the visible tray icons in the toolbar, key, x,y,WxH and id
        return s.toolbar ? s.toolbar->describeTrayIcons() : std::string();
    }
    if (cmd == "_tray") {
        // _tray: the system tray items: key, id, status, icon, menu
        return s.tray ? s.tray->describe() : std::string();
    }
    if (cmd == "_menu") {
        Menu *m = s.openMenu();
        return m ? "open" : "closed";
    }
    if (cmd == "_testkey") {
        // _testkey CODE press|release: a key (evdev code) of the
        // FBWL_TEST_KEYBOARD keyboard
        auto w = splitWs(line);
        if (!s.m_testKeyboard || w.size() < 3)
            return "error: no test keyboard (FBWL_TEST_KEYBOARD=1)";
        wlr_keyboard_key_event ev{};
        ev.time_msec = s.nowMsec();
        ev.keycode = static_cast<uint32_t>(atoi(w[1].c_str()));
        ev.update_state = true;
        ev.state = w[2] == "press" ? WL_KEYBOARD_KEY_STATE_PRESSED : WL_KEYBOARD_KEY_STATE_RELEASED;
        wlr_keyboard_notify_key(s.m_testKeyboard, &ev);
        return "ok";
    }
    if (cmd == "_menuitem") {
        // _menuitem PREFIX: the middle of the first item of the open menus
        // (the deepest first) whose label starts with PREFIX, "x y"
        std::string t = trim(line);
        size_t sp = t.find_first_of(" \t");
        std::string prefix = sp == std::string::npos ? std::string() : trim(t.substr(sp));
        std::vector<Menu *> chain;
        for (Menu *m = s.openMenu(); m; m = m->openSubmenu)
            chain.insert(chain.begin(), m);
        for (Menu *m : chain) {
            int cx, cy;
            if (m->itemCenter(prefix, cx, cy))
                return std::to_string(cx) + " " + std::to_string(cy);
        }
        return "none";
    }
    if (cmd == "_menus") {
        // _menus: the open menus, the top one first, each "x,y WxH TITLE"
        std::string out;
        for (Menu *m = s.openMenu(); m; m = m->openSubmenu)
            out += std::to_string(m->x) + "," + std::to_string(m->y) + " " + std::to_string(m->width) + "x" +
                   std::to_string(m->height) + " " + m->title + "\n";
        return out.empty() ? "closed" : out;
    }
    if (cmd == "_menuwidth") {
        // _menuwidth: the open menu's width in pixels, borders included
        Menu *m = s.openMenu();
        return m ? std::to_string(m->width) : "closed";
    }
    if (cmd == "result") {
        // fluxbox-remote result: what the last command that has one found
        // (ClientPatternTest); only read, as the queries
        return s.commandResult;
    }
    if (!s.config.scrBool("allowRemoteActions", false) && !getenv("FBWL_ALLOW_REMOTE")) {
        // fluxbox requires allowRemoteActions for fluxbox-remote; queries above are harmless
        return "error: session.screen0.allowRemoteActions is false";
    }
    return s.executeCommand(line) ? "ok" : "error: unknown command";
}

} // namespace fbwl
