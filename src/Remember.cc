// Remember.cc - applies the fluxbox "apps" file to new windows.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Remember.hh"
#include "Corners.hh"

#include "AppsEdit.hh"

#include "FocusProtection.hh"
#include "Client.hh"
#include "Output.hh"
#include "Server.hh"
#include "StringUtil.hh"
#include "Window.hh"

#include <cmath>

namespace fbwl {

void Remember::load(const std::string &path) {
    m_path = path;
    // before it is read: a change while it is read is seen the next time
    m_stamp = fileStamp(path);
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

void Remember::checkReload() {
    if (m_path.empty() || fileStamp(m_path) == m_stamp)
        return;
    wlr_log(WLR_INFO, "apps: %s changed: read again", m_path.c_str());
    load(m_path);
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

Client *Remember::parentFor(Client *c) {
    if (c->ownParent())
        return nullptr;
    Rule *r = find(c);
    const AppProperty *p = r ? r->app->find("parent") : nullptr;
    if (!p)
        return nullptr;
    if (toLower(trim(p->value)) != "focused") {
        wlr_log(WLR_ERROR, "apps: [Parent] {%s}: focused", p->value.c_str());
        return nullptr;
    }
    // the window it was opened from: the focused one, the same program's
    Window *f = m_server.focused;
    Client *fc = f ? f->active() : nullptr;
    if (!fc || fc == c || fc->appId().empty() || fc->appId() != c->appId())
        return nullptr;
    return fc;
}

Window *Remember::groupTarget(Client *c) {
    Rule *r = find(c);
    if (!r || r->app->group < 0)
        return nullptr;
    // [Tab] {no}: not in a tab group
    if (const AppProperty *t = r->app->find("tab"))
        if (!toBool(t->value, true))
            return nullptr;
    int g = r->app->group;
    std::string opts = toLower(g < (int)m_file.groupOptions.size() ? m_file.groupOptions[g] : "");
    bool same_ws = opts.find("workspace") != std::string::npos;
    for (Window *w : m_server.windows) {
        if (same_ws && w->workspace != m_server.currentWorkspace)
            continue;
        if (!w->tabbable)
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
    if (const AppProperty *p = a.find("focusnewwindow"))
        w->focusNewWindow = yes(p->value) ? 1 : 0;
    if (const AppProperty *p = a.find("ignoresizehints"))
        w->ignoreSizeHints = yes(p->value);
    if (const AppProperty *p = a.find("tab"))
        w->tabbable = toBool(p->value, true);
    if (const AppProperty *p = a.find("roundcorners")) {
        // [RoundCorners] {none}, {8}, {TopLeft TopRight 12}: the rest the style's
        RoundCornersRule rule;
        if (parseRoundCornersRule(p->value, rule)) {
            w->roundCornersRuleSet = rule.cornersSet;
            w->roundCornersRule = rule.corners;
            w->roundRadiusRule = rule.radius;
            w->updateFrame(); // the frame with its corners
        } else {
            wlr_log(WLR_ERROR, "apps: [RoundCorners] {%s}: none, a radius, TopLeft TopRight BottomLeft BottomRight",
                    p->value.c_str());
        }
    }
    if (const AppProperty *p = a.find("contenttype")) {
        std::string v = toLower(trim(p->value));
        if (v == "none" || v == "photo" || v == "video" || v == "game")
            w->contentTypeRule = v;
        else
            wlr_log(WLR_ERROR, "apps: [ContentType] {%s}: none, photo, video or game", p->value.c_str());
    }
}

// --- Remember... -------------------------------------------------------------

const std::vector<std::pair<std::string, std::string>> &Remember::menuAttributes() {
    static const std::vector<std::pair<std::string, std::string>> a = {
        {"workspace", "Workspace"},   {"jump", "Jump to workspace"}, {"head", "Head"},
        {"dimensions", "Dimensions"}, {"position", "Position"},      {"sticky", "Sticky"},
        {"deco", "Decorations"},      {"shaded", "Shaded"},          {"minimized", "Minimized"},
        {"maximized", "Maximized"},   {"fullscreen", "Fullscreen"},  {"alpha", "Transparency"},
        {"layer", "Layer"},           {"roundcorners", "Round Corners"},
        {"close", "Save on close"},
    };
    return a;
}

int Remember::ruleIndex(Client *c) const {
    for (size_t i = 0; i < m_rules.size(); ++i) {
        const Rule &r = m_rules[i];
        if (r.app->transient != (c->transientFor() != nullptr) && r.app->transient)
            continue;
        if (r.pattern.empty() || !r.pattern.matchesClient(m_server, c))
            continue;
        return static_cast<int>(i);
    }
    return -1;
}

bool Remember::hasEntry(Client *c) const { return ruleIndex(c) >= 0; }

bool Remember::remembers(Client *c, const std::string &attr) const {
    int i = ruleIndex(c);
    return i >= 0 && m_rules[i].app->find(attr) != nullptr;
}

std::string Remember::entryPattern(Client *c) const {
    // like fluxbox' Remember::add: the instance and class names, the role
    std::string p = "(name=" + appsEscapePattern(c->instanceName()) + ") (class=" + appsEscapePattern(c->className()) + ")";
    if (!c->role().empty())
        p += " (role=" + appsEscapePattern(c->role()) + ")";
    return p;
}

std::string Remember::valueOf(Client *c, Window *w, const std::string &attr, std::string &arg) const {
    arg.clear();
    auto yn = [](bool b) { return std::string(b ? "yes" : "no"); };
    Output *o = m_server.outputForWindow(w);
    wlr_box area = o ? m_server.usableArea(o) : wlr_box{0, 0, 0, 0};
    // the size and place it has when it is neither maximized nor fullscreen
    // (maximize keeps them per direction, fullscreen in savedGeom)
    bool fs = w->fullscreen && w->hasSavedGeom;
    int nx = fs ? w->savedGeom.x : w->maxH ? w->savedX : w->x;
    int ny = fs ? w->savedGeom.y : w->maxV ? w->savedY : w->y;
    int nw = fs ? w->savedGeom.width : w->maxH ? w->savedW : w->w;
    int nh = fs ? w->savedGeom.height : w->maxV ? w->savedH : w->h;
    if (attr == "workspace")
        return std::to_string(w->workspace);
    if (attr == "jump" || attr == "close")
        return "yes";
    if (attr == "head")
        return std::to_string((o ? m_server.outputIndex(o) : 0) + 1);
    if (attr == "dimensions")
        return std::to_string(nw) + " " + std::to_string(nh);
    if (attr == "position") {
        arg = "UPPERLEFT";
        return std::to_string(nx - area.x) + " " + std::to_string(ny - area.y);
    }
    if (attr == "sticky")
        return yn(w->sticky);
    if (attr == "deco") {
        for (const char *n : {"NORMAL", "NONE", "BORDER", "TAB", "TINY", "TOOL"})
            if (parseDeco(n) == w->deco)
                return n;
        char buf[16];
        snprintf(buf, sizeof buf, "0x%x", w->deco);
        return buf;
    }
    if (attr == "shaded")
        return yn(w->shaded);
    if (attr == "minimized")
        return yn(w->minimized);
    if (attr == "maximized")
        return w->maxH && w->maxV ? "yes" : w->maxH ? "horz" : w->maxV ? "vert" : "no";
    if (attr == "fullscreen")
        return yn(w->fullscreen);
    if (attr == "alpha")
        return std::to_string(w->focusAlpha) + " " + std::to_string(w->unfocusAlpha);
    if (attr == "layer")
        return std::to_string(layerToFluxboxNumber(w->layer));
    if (attr == "roundcorners")
        return roundCornersRuleText(w->roundCorners(), w->roundRadius());
    (void)c;
    return {};
}

bool Remember::save(const std::string &text) {
    if (m_path.empty())
        return false;
    // a new file next to it, then over it: never half a file
    std::string tmp = m_path + ".new";
    FILE *f = fopen(tmp.c_str(), "w");
    if (!f) {
        wlr_log(WLR_ERROR, "apps: cannot write %s", tmp.c_str());
        return false;
    }
    bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    ok = fclose(f) == 0 && ok;
    if (!ok || rename(tmp.c_str(), m_path.c_str()) != 0) {
        wlr_log(WLR_ERROR, "apps: cannot write %s", m_path.c_str());
        remove(tmp.c_str());
        return false;
    }
    load(m_path);
    return true;
}

void Remember::toggle(Client *c, Window *w, const std::string &attr) {
    if (!c || !w)
        return;
    checkReload(); // its rule found in the file as it is now
    std::string text = readFile(m_path);
    int idx = ruleIndex(c);
    const AppRule *r = idx >= 0 ? m_rules[idx].app : nullptr;
    // an [app] in a [group]: an entry of its own before the group (it
    // comes first), the group stays as it is
    bool own = r && r->groupLine == 0 && r->lineEnd > r->line;
    if (r && own && r->find(attr)) {
        std::string out = appsRemoveProperty(text, static_cast<size_t>(idx), attr);
        // the last thing it remembered: the entry goes too; an empty one
        // would still be the first that matches, the rules after it
        // never used for this window
        AppsFile f = parseApps(out);
        if (static_cast<size_t>(idx) < f.rules.size() && f.rules[idx].props.empty())
            out = appsRemoveRule(out, static_cast<size_t>(idx));
        save(out);
        return;
    }
    if (r && !own && r->find(attr))
        return; // the group's: not changed from here
    if (!own) {
        int line = 0;
        text = appsAddRule(text, entryPattern(c), r ? r->groupLine : 0, line);
        AppsFile f = parseApps(text);
        idx = -1;
        for (size_t i = 0; i < f.rules.size(); ++i)
            if (f.rules[i].line == line)
                idx = static_cast<int>(i);
        if (idx < 0)
            return;
    }
    std::string arg, value = valueOf(c, w, attr, arg);
    save(appsSetProperty(text, static_cast<size_t>(idx), attr, arg, value));
}

void Remember::forget(Client *c) {
    checkReload();
    int idx = ruleIndex(c);
    if (idx < 0)
        return;
    const AppRule *r = m_rules[idx].app;
    if (r->groupLine > 0 || r->lineEnd <= r->line)
        return; // in a [group]: that is edited by hand
    save(appsRemoveRule(readFile(m_path), static_cast<size_t>(idx)));
}

void Remember::clientClosing(Client *c, Window *w) {
    if (!c || !w)
        return;
    checkReload();
    int idx = ruleIndex(c);
    if (idx < 0)
        return;
    const AppRule *r = m_rules[idx].app;
    const AppProperty *close = r->find("close");
    if (!close || !yes(close->value) || r->groupLine > 0 || r->lineEnd <= r->line)
        return;
    // fluxbox' save on close: what is remembered gets the values now
    std::string text = readFile(m_path), orig = text;
    for (const auto &[attr, label] : menuAttributes()) {
        if (attr == "close" || !r->find(attr))
            continue;
        std::string arg, value = valueOf(c, w, attr, arg);
        text = appsSetProperty(text, static_cast<size_t>(idx), attr, arg, value);
    }
    if (text != orig)
        save(text);
}

} // namespace fbwl
