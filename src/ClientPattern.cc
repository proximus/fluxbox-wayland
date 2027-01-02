// ClientPattern.cc - fluxbox client patterns.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "ClientPattern.hh"
#include "Client.hh"
#include "Output.hh"
#include "Server.hh"
#include "StringUtil.hh"
#include "Window.hh"

namespace fbwl {

bool ClientPattern::parse(const std::string &text) {
    m_terms.clear();
    m_text = text;
    m_errorCol = -1;
    size_t pos = 0;
    while (true) {
        skipWs(text, pos);
        if (pos >= text.size() || text[pos] != '(')
            break;
        size_t open = pos;
        auto inner = takeDelimited(text, pos, '(', ')');
        if (!inner) {
            m_errorCol = static_cast<int>(open); // the terms before it kept, as before
            return false;
        }
        Term t;
        std::string s = trim(*inner);
        size_t eq = s.find('=');
        if (eq == std::string::npos) {
            // "(workspace)" means "(workspace=[current])", "(xterm)" means "(name=xterm)"
            static const char *props[] = {"name", "class", "title", "role", "transient", "maximized",
                                          "maximizedhorizontal", "maximizedvertical", "minimized",
                                          "iconified", "fullscreen", "shaded", "stuck", "sticky",
                                          "focushidden", "iconhidden", "urgent", "workspace",
                                          "workspacename", "head", "layer", "screen"};
            std::string l = toLower(s);
            bool is_prop = false;
            for (const char *p : props)
                is_prop |= l == p;
            if (is_prop) {
                t.prop = l;
                t.value = "[current]";
            } else {
                t.prop = "name";
                t.value = s;
            }
        } else {
            bool neg = eq > 0 && s[eq - 1] == '!';
            t.prop = toLower(trim(s.substr(0, neg ? eq - 1 : eq)));
            t.value = trim(s.substr(eq + 1));
            t.negate = neg;
        }
        if (t.value.size() >= 2 && t.value.front() == '[' && t.value.back() == ']') {
            t.special = true;
            t.value = toLower(t.value);
        } else {
            try {
                t.re = std::regex(t.value, std::regex::extended);
            } catch (const std::regex_error &) {
                t.re = std::regex(std::regex_replace(t.value, std::regex(R"([.^$|()\[\]{}*+?\\])"), R"(\$&)"));
            }
        }
        m_terms.push_back(std::move(t));
    }
    return true;
}

std::string ClientPattern::property(const Server &s, const Window *w, const Client *c,
                                    const Term &t) const {
    const std::string &p = t.prop;
    auto yn = [](bool b) { return std::string(b ? "yes" : "no"); };
    if (!c && w)
        c = w->active();
    if (p == "name")
        return c ? c->instanceName() : "";
    if (p == "class")
        return c ? c->className() : "";
    if (p == "title")
        return w ? w->title() : (c ? c->displayTitle() : "");
    if (p == "role")
        return c ? c->role() : "";
    if (p == "transient")
        return yn(c && c->transientFor());
    if (p == "contenttype")
        return s.contentType(c); // what it says it shows: none, photo, video, game
    if (!w)
        return "";
    if (p == "maximized")
        return yn(w->isMaximized());
    if (p == "maximizedhorizontal")
        return yn(w->maxH);
    if (p == "maximizedvertical")
        return yn(w->maxV);
    if (p == "minimized" || p == "iconified")
        return yn(w->minimized);
    if (p == "fullscreen")
        return yn(w->fullscreen);
    if (p == "shaded")
        return yn(w->shaded);
    if (p == "stuck" || p == "sticky")
        return yn(w->sticky);
    if (p == "focushidden")
        return yn(w->focusHidden);
    if (p == "iconhidden")
        return yn(w->iconHidden);
    if (p == "urgent")
        return yn(w->urgent);
    if (p == "workspace")
        return std::to_string(w->workspace);
    if (p == "workspacename")
        return s.workspaceName(w->workspace);
    if (p == "head")
        return std::to_string(s.outputIndex(s.outputForWindow(w)) + 1);
    if (p == "layer")
        return layerName(w->layer);
    if (p == "screen")
        return "0";
    return "";
}

bool ClientPattern::matchTerm(const Server &s, const Window *w, const Client *c, const Term &t) const {
    bool r;
    if (t.special) {
        if (t.prop == "workspace" && t.value == "[current]")
            r = w && (w->workspace == s.currentWorkspace || w->sticky);
        else if (t.prop == "head" && (t.value == "[current]" || t.value == "[mouse]"))
            r = w && s.outputForWindow(w) == s.cursorOutput();
        else if (t.prop == "layer" && t.value == "[current]")
            r = w && s.focused && w->layer == s.focused->layer;
        else if (t.value == "[current]" && s.focused)
            r = property(s, w, c, t) == property(s, s.focused, nullptr, t);
        else
            r = false;
    } else {
        std::string v = property(s, w, c, t);
        r = std::regex_match(v, t.re);
    }
    return t.negate ? !r : r;
}

bool ClientPattern::matches(const Window *w, const Client *c, bool anyWorkspace) const {
    if (!w)
        return false;
    for (const Term &t : m_terms) {
        if (anyWorkspace && (t.prop == "workspace" || t.prop == "workspacename"))
            continue;
        if (!matchTerm(w->server, w, c, t))
            return false;
    }
    return true;
}

bool ClientPattern::matchesClient(const Server &s, const Client *c) const {
    for (const Term &t : m_terms)
        if (!matchTerm(s, c ? c->window : nullptr, c, t))
            return false;
    return true;
}

} // namespace fbwl
