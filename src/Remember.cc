// Remember.cc - applies the fluxbox "apps" file to new windows.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Remember.hh"

#include "FocusProtection.hh"
#include "Client.hh"
#include "Output.hh"
#include "Server.hh"
#include "StringUtil.hh"
#include "Window.hh"

#include <cmath>

namespace fbwl {

void Remember::load(const std::string &path) {
    bool ok = false;
    std::string text = readFile(path, &ok);
    m_file = ok ? parseApps(text) : AppsFile{};
    m_rules.clear();
    for (const AppRule &r : m_file.rules) {
        Rule rule;
        rule.pattern.parse(r.pattern);
        rule.app = &r;
        m_rules.push_back(std::move(rule));
    }
    for (const auto &e : m_file.errors)
        wlr_log(WLR_INFO, "apps: %s", e.c_str());
}

Remember::Rule *Remember::find(Client *c) {
    for (Rule &r : m_rules) {
        if (r.app->transient != (c->transientFor() != nullptr) && r.app->transient)
            continue;
        if (r.app->count > 0 && r.matched >= r.app->count)
            continue;
        if (r.pattern.empty() || !r.pattern.matchesClient(m_server, c))
            continue;
        return &r;
    }
    return nullptr;
}

Window *Remember::groupTarget(Client *c) {
    Rule *r = find(c);
    if (!r || r->app->group < 0)
        return nullptr;
    int g = r->app->group;
    std::string opts = toLower(g < (int)m_file.groupOptions.size() ? m_file.groupOptions[g] : "");
    bool same_ws = opts.find("workspace") != std::string::npos;
    for (Window *w : m_server.windows) {
        if (same_ws && w->workspace != m_server.currentWorkspace)
            continue;
        for (Client *o : w->clients) {
            if (o == c)
                continue;
            for (Rule &other : m_rules)
                if (other.app->group == g && other.pattern.matchesClient(m_server, o))
                    return w;
        }
    }
    return nullptr;
}

namespace {

// "50%" of `ref` or a plain number
int dim(const std::string &s, int ref) {
    std::string t = trim(s);
    if (!t.empty() && t.back() == '%') {
        auto v = toDouble(t.substr(0, t.size() - 1));
        return v ? static_cast<int>(std::lround(*v * ref / 100.0)) : 0;
    }
    auto v = toInt(t);
    return v ? *v : 0;
}

bool yes(const std::string &v) { return toBool(v, false); }

} // namespace

void Remember::apply(Client *c, Window *w) {
    Rule *r = find(c);
    if (!r)
        return;
    ++r->matched;
    const AppRule &a = *r->app;

    Output *o = m_server.outputForWindow(w);
    if (const AppProperty *p = a.find("head")) {
        if (auto n = toInt(p->value))
            if (Output *ho = m_server.outputByIndex(*n - 1))
                o = ho;
    }
    wlr_box area = o ? m_server.usableArea(o) : wlr_box{0, 0, 1920, 1080};

    if (const AppProperty *p = a.find("workspace"))
        if (auto n = toInt(p->value))
            w->workspace = std::clamp(*n, 0, m_server.workspaceCount - 1);
    if (const AppProperty *p = a.find("dimensions")) {
        auto parts = splitWs(p->value);
        if (parts.size() >= 2) {
            int nw = dim(parts[0], area.width), nh = dim(parts[1], area.height);
            if (nw > 0 && nh > 0)
                w->resizeClient(nw, nh);
        }
    }
    if (const AppProperty *p = a.find("position")) {
        auto parts = splitWs(p->value);
        if (parts.size() >= 2) {
            int px = dim(parts[0], area.width), py = dim(parts[1], area.height);
            int fw = w->frameWidth(), fh = w->frameHeight();
            std::string anchor = toLower(p->arg.empty() ? "topleft" : p->arg);
            int nx = area.x + px, ny = area.y + py;
            if (anchor == "wincenter" || anchor == "center") {
                nx = area.x + area.width / 2 - fw / 2 + px;
                ny = area.y + area.height / 2 - fh / 2 + py;
            } else {
                bool right = anchor.find("right") != std::string::npos;
                bool bottom = anchor.find("bottom") != std::string::npos || anchor.find("lower") != std::string::npos;
                bool hcenter = anchor == "top" || anchor == "bottom";
                bool vcenter = anchor == "left" || anchor == "right";
                if (right)
                    nx = area.x + area.width - fw - px;
                if (bottom)
                    ny = area.y + area.height - fh - py;
                if (hcenter)
                    nx = area.x + (area.width - fw) / 2 + px;
                if (vcenter)
                    ny = area.y + (area.height - fh) / 2 + py;
            }
            w->move(nx, ny);
        }
    }
    if (const AppProperty *p = a.find("layer")) {
        Layer l;
        if (auto n = toInt(p->value))
            w->layer = layerFromFluxboxNumber(*n);
        else if (parseLayer(p->value, l))
            w->layer = l;
    }
    if (const AppProperty *p = a.find("deco"))
        w->deco = parseDeco(p->value, w->deco);
    if (const AppProperty *p = a.find("sticky"))
        w->sticky = yes(p->value);
    if (const AppProperty *p = a.find("alpha")) {
        auto parts = splitWs(p->value);
        if (!parts.empty()) {
            int f = toInt(parts[0]).value_or(255);
            int u = parts.size() > 1 ? toInt(parts[1]).value_or(f) : f;
            w->focusAlpha = f;
            w->unfocusAlpha = u;
            w->customAlpha = true;
        }
    }
    if (const AppProperty *p = a.find("focusprotection"))
        w->focusProtection = parseFocusProtection(p->value);
    if (const AppProperty *p = a.find("focushidden"))
        w->focusHidden = yes(p->value);
    if (const AppProperty *p = a.find("iconhidden"))
        w->iconHidden = yes(p->value);
    if (const AppProperty *p = a.find("hidden"))
        w->focusHidden = w->iconHidden = yes(p->value);
    if (const AppProperty *p = a.find("minimized"))
        w->minimized = yes(p->value);
    if (const AppProperty *p = a.find("shaded"))
        w->shaded = yes(p->value);
    if (const AppProperty *p = a.find("maximized")) {
        std::string v = toLower(p->value);
        bool h = v == "yes" || v == "horz" || v == "horizontal";
        bool vv = v == "yes" || v == "vert" || v == "vertical";
        if (h || vv)
            w->setMaximized(h, vv);
    }
    if (const AppProperty *p = a.find("fullscreen"))
        if (yes(p->value))
            w->setFullscreen(true);
    if (const AppProperty *p = a.find("jump"))
        if (yes(p->value) && w->workspace != m_server.currentWorkspace)
            m_server.setWorkspace(w->workspace);
}

} // namespace fbwl
