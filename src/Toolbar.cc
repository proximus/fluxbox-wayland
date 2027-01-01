// Toolbar.cc - the fluxbox toolbar.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Toolbar.hh"
#include "Corners.hh"
#include "Menu.hh"
#include "CommandParser.hh"
#include "Client.hh"
#include "IdlePolicy.hh"
#include "Image.hh"
#include "Output.hh"
#include "IconTheme.hh"
#include "Audio.hh"
#include "ToolbarSettings.hh"
#include "StringUtil.hh"
#include "Trace.hh"
#include "Window.hh"
#include "Commands.hh"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>

namespace fbwl {

Toolbar::Toolbar(Server &s) : m_server(s) {
    tag = {NodeTag::Toolbar, this};
    tree = wlr_scene_tree_create(s.treeFor(Layer::Dock));
    tree->node.data = &tag;
    // where the toolbar takes the pointer: laid out with it (arrange), so
    // a click finds it also before its picture is drawn (that is at most
    // once a frame, the first one after the monitor's first frame) and at
    // its new size before the next picture; invisible (not drawn)
    const float none[4] = {0, 0, 0, 0};
    m_inputRect = wlr_scene_rect_create(tree, 1, 1, none);
    m_inputRect->node.data = &tag;
    m_image = std::make_unique<SceneImage>(tree);
    m_image->node()->data = &tag;
    const float black[4] = {0, 0, 0, 0};
    m_dimRect = wlr_scene_rect_create(tree, 1, 1, black);
    m_dimRect->node.data = &tag;
    wlr_scene_node_set_enabled(&m_dimRect->node, false);
    m_dimTimer = wl_event_loop_add_timer(s.loop, [](void *d) -> int {
        auto *t = static_cast<Toolbar *>(d);
        if (!t->m_pointerInside && t->m_dimAfterMs > 0)
            t->fadeTo(1.0 - t->m_dimLevel, 800);
        return 0;
    }, this);
    m_fadeTimer = wl_event_loop_add_timer(s.loop, [](void *d) -> int {
        static_cast<Toolbar *>(d)->fadeStep();
        return 0;
    }, this);
    reconfigure();
}

Toolbar::~Toolbar() {
    if (m_hideTimer)
        wl_event_source_remove(m_hideTimer);
    wl_event_source_remove(m_dimTimer);
    wl_event_source_remove(m_fadeTimer);
    m_image.reset();
    wlr_scene_node_destroy(&tree->node);
}

void Toolbar::reconfigure() {
    Config &c = m_server.config;
    m_visible = c.scrBool("toolbar.visible", true);
    m_autoHide = c.scrBool("toolbar.autoHide", false);
    m_dimAfterMs = parseDimAfter(c.scr("toolbar.dimAfter", "0"));
    m_dimLevel = parseDimLevel(c.scr("toolbar.dimLevel", "25"), 0.25);
    if (m_dimAfterMs == 0) {
        wl_event_source_timer_update(m_dimTimer, 0);
        fadeTo(0, 150);
    } else if (!m_pointerInside) {
        if (m_dimTo > 0)
            fadeTo(1.0 - m_dimLevel, 300); // dimmed already: the new level
        else
            armDim();
    }
    Layer l = Layer::Dock;
    parseLayer(c.scr("toolbar.layer", "Dock"), l);
    m_layer = l;
    m_autoRaise = c.scrBool("toolbar.autoRaise", false);
    m_raised = false;
    wlr_scene_node_reparent(&tree->node, m_server.treeFor(l));
    wlr_scene_node_raise_to_top(&tree->node);
    if (m_autoRaise && m_pointerInside)
        setRaised(true);
    std::string mode = c.scr("iconbar.mode", "{static groups} (workspace)");
    std::string rest;
    // the options in braces, like fluxbox' FocusableList::parseArgs: none
    // given means neither (a button per client, in focus order)
    m_iconGroups = m_iconStatic = false;
    for (const std::string &g : braceGroups(mode, &rest))
        for (const std::string &o : splitWs(g)) {
            std::string lo = toLower(o);
            m_iconGroups |= lo == "groups";
            m_iconStatic |= lo == "static";
        }
    // like fluxbox: no pattern is all windows ("{static groups}", the menu's
    // All Windows), "none" no buttons at all
    m_iconNone = iequals(trim(rest), "none");
    m_iconPattern = ClientPattern();
    if (!m_iconNone && !rest.empty())
        m_iconPattern.parse(rest);
    // iconbar.iconifiedPattern: the text around a minimized window's title
    std::string ip = c.scr("iconbar.iconifiedPattern", "( %t )");
    size_t t = ip.find("%t");
    m_iconifiedPre = t == std::string::npos ? std::string() : ip.substr(0, t);
    m_iconifiedPost = t == std::string::npos ? std::string() : ip.substr(t + 2);
    auto pins = [&](const char *res) {
        std::vector<std::string> out;
        std::string v = toLower(c.scr(res, ""));
        for (char &ch : v)
            if (ch == ',')
                ch = ' ';
        for (const std::string &n : splitWs(v))
            out.push_back(n);
        return out;
    };
    m_pinLeft = pins("systray.pinLeft");
    m_pinRight = pins("systray.pinRight");

    m_tools.clear();
    std::string tools = c.scr("toolbar.tools", kDefaultToolbarTools);
    for (const auto &t : split(tools, ',')) {
        std::string n = toLower(t);
        Tool tool;
        if (n == "prevworkspace")
            tool.type = ToolType::PrevWorkspace;
        else if (n == "workspacename")
            tool.type = ToolType::WorkspaceName;
        else if (n == "nextworkspace")
            tool.type = ToolType::NextWorkspace;
        else if (n == "iconbar")
            tool.type = ToolType::Iconbar;
        else if (n == "systemtray")
            tool.type = ToolType::SystemTray;
        else if (n == "prevwindow")
            tool.type = ToolType::PrevWindow;
        else if (n == "nextwindow")
            tool.type = ToolType::NextWindow;
        else if (n == "clock")
            tool.type = ToolType::Clock;
        else if (n == "keyboardlayout")
            tool.type = ToolType::KeyboardLayout; // fluxbox-wayland
        else if (n == "fps")
            tool.type = ToolType::Fps; // fluxbox-wayland
        else if (n == "volume")
            tool.type = ToolType::Volume; // fluxbox-wayland
        else if (n == "spacer" || n.rfind("spacer_", 0) == 0) {
            // like fluxbox: spacer shares the room with the iconbar,
            // spacer_N is N pixels (spacer_0, spacer_x: none)
            tool.type = ToolType::Spacer;
            if (n != "spacer") {
                tool.size = atoi(n.c_str() + 7);
                if (tool.size < 1)
                    continue;
            }
        } else if (n.rfind("button.", 0) == 0) {
            // like fluxbox: its label (none: no button) and a command for
            // each mouse button: each run of text between the ':' is one
            // (fluxbox' stringtok), so "a : : b" is a for the left button
            // and b for the right one, the blank middle one none; "a::b"
            // is a and b
            tool.type = ToolType::Button;
            std::string res = "toolbar." + trim(t);
            tool.label = trim(c.scr(res + ".label", ""));
            if (tool.label.empty())
                continue;
            std::string cmds = c.scr(res + ".commands", "");
            for (size_t p = cmds.find_first_not_of(':'); p != std::string::npos; p = cmds.find_first_not_of(':', p)) {
                size_t e = cmds.find(':', p);
                std::string text = trim(cmds.substr(p, e == std::string::npos ? std::string::npos : e - p));
                tool.commands.push_back(text.empty() ? nullptr : std::shared_ptr<Command>(buildCommand(m_server, text)));
                p = e;
            }
        } else
            continue;
        tool.name = n;
        m_tools.push_back(std::move(tool));
    }
    // the volume tool keeps up with the volume (changes made elsewhere too)
    if (hasTool(ToolType::Volume) && m_server.audio)
        m_server.audio->follow();
    arrange();
}

void Toolbar::toggleVisible() {
    m_visible = !m_visible;
    m_server.config.setScr("toolbar.visible", m_visible ? "true" : "false");
    m_server.arrangeOutputs();
}

void Toolbar::toggleAbove() {
    bool above = tree->node.parent == m_server.treeFor(Layer::AboveDock);
    wlr_scene_node_reparent(&tree->node, m_server.treeFor(above ? Layer::Dock : Layer::AboveDock));
    wlr_scene_node_raise_to_top(&tree->node);
}

std::string Toolbar::clockText() const {
    std::string fmt = m_server.config.scr("strftimeFormat", "%k:%M");
    char buf[256];
    time_t now = time(nullptr);
    tm lt;
    localtime_r(&now, &lt);
    size_t n = strftime(buf, sizeof buf, fmt.c_str(), &lt);
    return std::string(buf, n);
}

// The iconbar's buttons in fluxbox' order (FocusableList::getListFromOptions):
// {static} the order the windows (clients) were created in, otherwise the
// focus order, most recent first; {groups} a button per window (tab group),
// otherwise one per client.
std::vector<Toolbar::IconEntry> Toolbar::iconEntries() const {
    if (m_iconNone)
        return {};
    std::vector<Window *> order;
    if (m_iconStatic) {
        order.assign(m_server.windows.begin(), m_server.windows.end());
        // a window by its oldest tab: it keeps its place when tabs come or go
        if (!m_iconGroups) {
            auto oldest = [](const Window *w) {
                uint64_t o = UINT64_MAX;
                for (const Client *c : w->clients)
                    o = std::min<uint64_t>(o, c->creationOrder);
                return o;
            };
            std::stable_sort(order.begin(), order.end(),
                             [&](const Window *a, const Window *b) { return oldest(a) < oldest(b); });
        }
    } else {
        for (Window *w : m_server.focusOrder)
            if (std::find(m_server.windows.begin(), m_server.windows.end(), w) != m_server.windows.end())
                order.push_back(w);
        for (Window *w : m_server.windows)
            if (std::find(order.begin(), order.end(), w) == order.end())
                order.push_back(w);
    }
    std::vector<IconEntry> out;
    for (Window *w : order) {
        if (w->iconHidden || w->layer == Layer::Desktop || w->clients.empty())
            continue;
        // wants attention on another workspace: its button shows here too
        // (a click goes there), whatever workspace the iconbar mode wants
        bool elsewhere = w->urgent && !w->onWorkspace(m_server.currentWorkspace);
        if (m_iconGroups) {
            Client *c = w->active();
            if (c && c->skipTaskbar())
                continue;
            if (!m_iconPattern.empty() && !m_iconPattern.matches(w, nullptr, elsewhere))
                continue;
            out.push_back({w, c});
            continue;
        }
        // a button per client: the active tab first unless static
        std::vector<Client *> cs(w->clients.begin(), w->clients.end());
        if (!m_iconStatic) {
            auto it = std::find(cs.begin(), cs.end(), w->active());
            if (it != cs.end())
                std::rotate(cs.begin(), it, it + 1);
        }
        for (Client *c : cs) {
            if (c->skipTaskbar())
                continue;
            if (!m_iconPattern.empty() && !m_iconPattern.matches(w, c, elsewhere))
                continue;
            out.push_back({w, c});
        }
    }
    // a window's buttons in the order of its tabs (they were sorted by when
    // each client was made: a tab dragged out and back was last)
    return out;
}

std::vector<Window *> Toolbar::attentionElsewhere() const {
    std::vector<Window *> out;
    for (Window *w : m_server.windows)
        if (w->urgent && !w->clients.empty() && !w->onWorkspace(m_server.currentWorkspace))
            out.push_back(w);
    return out;
}

// in step with the first such window's flashing (its button)
bool Toolbar::workspaceFlashOn() const {
    auto ws = attentionElsewhere();
    return !ws.empty() && ws.front()->flashOn();
}

// "Firefox (workspace 2), ..."
std::string Toolbar::attentionText() const {
    std::string out;
    for (Window *w : attentionElsewhere()) {
        if (!out.empty())
            out += ", ";
        out += w->title() + " (" + m_server.workspaceName(w->workspace) + ")";
    }
    return out;
}

std::string Toolbar::iconLabel(const IconEntry &e) const {
    // the window's title (with a SetTitle override) for its active client
    std::string title = !e.client || e.client == e.win->active() ? e.win->title() : e.client->displayTitle();
    if (e.win->minimized)
        title = m_iconifiedPre + title + m_iconifiedPost;
    return title;
}

// systray.pinLeft / pinRight: those first / last, in the order given; the
// others in between as they came. fluxbox matches X11 class names; here
// the StatusNotifierItem's id or title (case does not matter).
std::vector<Tray::Item *> Toolbar::trayItems() const {
    std::vector<Tray::Item *> all = m_server.tray ? m_server.tray->visibleItems() : std::vector<Tray::Item *>{};
    if (m_pinLeft.empty() && m_pinRight.empty())
        return all;
    auto rank = [](const std::vector<std::string> &pins, const Tray::Item *it) {
        std::string id = toLower(it->id), title = toLower(it->title);
        for (size_t i = 0; i < pins.size(); ++i)
            if (pins[i] == id || pins[i] == title)
                return static_cast<int>(i);
        return -1;
    };
    std::vector<std::pair<int, Tray::Item *>> left, right;
    std::vector<Tray::Item *> mid;
    for (Tray::Item *it : all) {
        int l = rank(m_pinLeft, it), r = l < 0 ? rank(m_pinRight, it) : -1;
        if (l >= 0)
            left.push_back({l, it});
        else if (r >= 0)
            right.push_back({r, it});
        else
            mid.push_back(it);
    }
    auto by = [](const auto &a, const auto &b) { return a.first < b.first; };
    std::stable_sort(left.begin(), left.end(), by);
    std::stable_sort(right.begin(), right.end(), by);
    std::vector<Tray::Item *> out;
    for (auto &p : left)
        out.push_back(p.second);
    out.insert(out.end(), mid.begin(), mid.end());
    for (auto &p : right)
        out.push_back(p.second);
    return out;
}

void Toolbar::arrange() {
    m_strutTop = m_strutBottom = m_strutLeft = m_strutRight = 0;
    int head = m_server.config.scrInt("toolbar.onhead", 1);
    m_output = m_server.outputByIndex(std::max(0, head - 1));
    if (!m_output)
        m_output = m_server.primaryOutput();
    if (!m_output || !m_visible) {
        wlr_scene_node_set_enabled(&tree->node, false);
        return;
    }
    // hide under fullscreen windows of the same output
    wlr_scene_node_set_enabled(&tree->node, true);

    const ToolbarTheme &t = m_server.theme.toolbar;
    int rc_h = m_server.config.scrInt("toolbar.height", 0);
    m_h = rc_h > 0 && rc_h < 100 ? rc_h + 2 * t.bevelWidth : t.effectiveHeight();
    int bw = t.borderWidth;
    wlr_box ob = m_output->box;
    // fluxbox' placements: the edge, then where along it (TopLeft: the top
    // edge, at its left; LeftTop: the left edge, at its top; Center: the
    // middle); widthPercent is of that edge's length
    std::string place = toLower(m_server.config.scr("toolbar.placement", "BottomCenter"));
    std::string end;
    for (auto [name, edge] : {std::pair{"top", Edge::Top}, std::pair{"bottom", Edge::Bottom},
                              std::pair{"left", Edge::Left}, std::pair{"right", Edge::Right}})
        if (place.rfind(name, 0) == 0) {
            m_edge = edge;
            end = place.substr(strlen(name));
            break;
        }
    if (end.empty()) {
        m_edge = Edge::Bottom;
        end = "center";
    }
    bool vert = vertical();
    // its round corners: toolbar.roundCorners, else toolbar.shaped's where
    // it stands off the screen's edges, as in fluxbox' table (BottomCenter:
    // its top two)
    if (t.cornersSet) {
        m_corners = t.corners;
    } else if (t.shaped) {
        m_corners = cornersOffEdges(place);
        if (!m_corners)
            m_corners = cornersOffEdges("BottomCenter"); // a placement it does not know: there
    } else {
        m_corners = 0;
    }
    // as high (across it) as its round corners need to be as round as set:
    // the two at one end together
    if (m_corners && t.cornerRadius > 0) {
        auto at = [&](unsigned c) { return m_corners & c ? t.cornerRadius : 0; };
        int need = vert ? std::max(at(CornerTopLeft) + at(CornerTopRight), at(CornerBottomLeft) + at(CornerBottomRight))
                        : std::max(at(CornerTopLeft) + at(CornerBottomLeft), at(CornerTopRight) + at(CornerBottomRight));
        m_h = std::max(m_h, need - 2 * bw);
    }
    int pct = std::clamp(m_server.config.scrInt("toolbar.widthPercent", 100), 1, 100);
    m_w = (vert ? ob.height : ob.width) * pct / 100 - 2 * bw;
    int W = physW(), H = physH();
    if (!vert) {
        m_x = end == "left" ? ob.x : end == "right" ? ob.x + ob.width - W : ob.x + (ob.width - W) / 2;
        m_y = m_edge == Edge::Top ? ob.y : ob.y + ob.height - H;
    } else {
        m_y = end == "top" ? ob.y : end == "bottom" ? ob.y + ob.height - H : ob.y + (ob.height - H) / 2;
        m_x = m_edge == Edge::Left ? ob.x : ob.x + ob.width - W;
    }

    if (!m_server.config.scrBool("toolbar.maxOver", false) && !m_autoHide) {
        switch (m_edge) {
        case Edge::Top: m_strutTop = H; break;
        case Edge::Bottom: m_strutBottom = H; break;
        case Edge::Left: m_strutLeft = W; break;
        case Edge::Right: m_strutRight = W; break;
        }
    }
    setHidden(m_autoHide && m_hidden);
    wlr_scene_rect_set_size(m_inputRect, W, H);
    layoutTools();
    render();
}

void Toolbar::setHidden(bool hidden) {
    m_hidden = hidden;
    // auto hidden: off its edge but for a few pixels
    int keep = std::max(2, m_server.theme.toolbar.borderWidth);
    int x = m_x, y = m_y;
    if (hidden)
        switch (m_edge) {
        case Edge::Top: y = m_y - physH() + keep; break;
        case Edge::Bottom: y = m_y + physH() - keep; break;
        case Edge::Left: x = m_x - physW() + keep; break;
        case Edge::Right: x = m_x + physW() - keep; break;
        }
    wlr_scene_node_set_position(&tree->node, x, y);
}

double Toolbar::cornerRadiusNow() const {
    return cornerRadius(physW(), physH(), m_server.theme.toolbar.cornerRadius);
}

int Toolbar::physW() const {
    int bw = m_server.theme.toolbar.borderWidth;
    return (vertical() ? m_h : m_w) + 2 * bw;
}

int Toolbar::physH() const {
    int bw = m_server.theme.toolbar.borderWidth;
    return (vertical() ? m_w : m_h) + 2 * bw;
}

double Toolbar::along(double lx, double ly) const {
    int bw = m_server.theme.toolbar.borderWidth;
    switch (m_edge) {
    case Edge::Right: // turned 90: its start at the top
        return ly - m_y - bw;
    case Edge::Left: // turned 270: its start at the bottom
        return m_w + bw - (ly - m_y);
    default:
        return lx - m_x - bw;
    }
}

wlr_box Toolbar::toolRect(int x, int w, bool full) const {
    const ToolbarTheme &t = m_server.theme.toolbar;
    int bw = t.borderWidth, bev = t.bevelWidth;
    int a = bw + x;                                                 // along, from its outer start
    int c = full ? 0 : bw + bev, d = full ? m_h + 2 * bw : std::max(1, m_h - 2 * bev); // across
    switch (m_edge) {
    case Edge::Right: // a point x,y of the horizontal one is at H - y, x
        return {m_x + (m_h + 2 * bw) - (c + d), m_y + a, d, w};
    case Edge::Left: // at y, W - x
        return {m_x + c, m_y + (m_w + 2 * bw) - (a + w), d, w};
    default:
        return {m_x + a, m_y + c, w, d};
    }
}

std::string Toolbar::describeTools() const {
    std::string out;
    for (const Tool &tl : m_tools)
        out += (out.empty() ? "" : " ") + tl.name + "@" + std::to_string(tl.x) + "+" + std::to_string(tl.w);
    return out;
}

// its round corners where it is laid out (as a horizontal one,
// turned at the left and right edge): the tools at its ends inside their
// curve
void Toolbar::endInsets(int &start, int &end) const {
    start = end = 0;
    const ToolbarTheme &t = m_server.theme.toolbar;
    if (!m_corners)
        return;
    // the screen's corners in the laid out one: turned 90 (right edge) its
    // top left is the screen's top right, turned 270 (left) its bottom left
    auto laidOut = [&](unsigned c) {
        struct { unsigned screen, laid; } map90[] = {{CornerTopRight, CornerTopLeft}, {CornerBottomRight, CornerTopRight},
                                                   {CornerTopLeft, CornerBottomLeft}, {CornerBottomLeft, CornerBottomRight}},
                                          map270[] = {{CornerBottomLeft, CornerTopLeft}, {CornerTopLeft, CornerTopRight},
                                                      {CornerBottomRight, CornerBottomLeft}, {CornerTopRight, CornerBottomRight}};
        if (m_edge != Edge::Left && m_edge != Edge::Right)
            return c;
        unsigned out = 0;
        for (auto m : m_edge == Edge::Right ? map90 : map270)
            if (c & m.screen)
                out |= m.laid;
        return out;
    };
    int bw = t.borderWidth, bev = t.bevelWidth;
    int W = m_w + 2 * bw, H = m_h + 2 * bw;
    cornerInsets(W, H, laidOut(m_corners), cornerRadius(W, H, t.cornerRadius), bw + bev, bw + bev, m_w - 2 * bev,
                 std::max(1, m_h - 2 * bev), start, end);
}

void Toolbar::layoutTools() {
    // the iconbar and a spacer without a size take a share of the room left
    auto relative = [](const Tool &tl) {
        return tl.type == ToolType::Iconbar || (tl.type == ToolType::Spacer && tl.size == 0);
    };
    int in_start = 0, in_end = 0;
    endInsets(in_start, in_end);
    const ToolbarTheme &t = m_server.theme.toolbar;
    int bev = t.bevelWidth;
    int inner_h = m_h - 2 * bev;
    int x = bev + in_start;
    int fixed = in_start + in_end;
    int ws_w = 0;
    for (int i = 0; i < m_server.workspaceCount; ++i)
        ws_w = std::max(ws_w, t.workspaceText.font.textWidth(m_server.workspaceName(i)));
    ws_w += 2 * (bev + 4);
    // the clock width does not change every second: measure a wide sample
    std::string sample = clockText();
    for (auto &c : sample)
        if (c >= '0' && c <= '9')
            c = '0';
    int clock_w = t.clockText.font.textWidth(sample) + 2 * (bev + 4);
    // the fps tool: room for three digits
    std::string fpsSample = formatNumber(m_server.config.scr("toolbar.fpsFormat", "%d fps"), 888);
    for (auto &c : fpsSample)
        if (c >= '0' && c <= '9')
            c = '0';
    int fps_w = t.clockText.font.textWidth(fpsSample) + 2 * (bev + 4);
    // the volume tool: a speaker and room for 100
    std::string volSample = formatNumber(m_server.config.scr("toolbar.volumeFormat", "%d%%"), 100);
    for (auto &c : volSample)
        if (c >= '0' && c <= '9')
            c = '0';
    // toolbar.volumePercent false: only the speaker, a square like the arrows
    bool volPercent = m_server.config.scrBool("toolbar.volumePercent", true);
    int vol_w = volPercent ? inner_h + t.clockText.font.textWidth(volSample) + 2 * (bev + 4) : inner_h;
    for (Tool &tool : m_tools) {
        switch (tool.type) {
        case ToolType::PrevWorkspace:
        case ToolType::NextWorkspace:
        case ToolType::PrevWindow:
        case ToolType::NextWindow:
            tool.w = inner_h;
            break;
        case ToolType::WorkspaceName:
            tool.w = ws_w;
            break;
        case ToolType::Clock:
            tool.w = clock_w;
            break;
        case ToolType::Fps:
            tool.w = fps_w;
            break;
        case ToolType::Volume:
            tool.w = vol_w;
            break;
        case ToolType::KeyboardLayout: {
            // a button: a keyboard symbol and the widest name (in
            // capitals), with room on both sides so it stands out
            int kw = 0;
            for (uint32_t i = 0; i < m_server.keyboardLayoutCount(); ++i)
                kw = std::max(kw, t.clockText.font.textWidth(layoutLabel(i)));
            tool.w = keyboardSymbolWidth(inner_h) + inner_h / 4 + kw + 2 * (bev + 4) + inner_h / 2;
            break;
        }
        case ToolType::SystemTray:
            // a square per visible item
            tool.w = m_server.tray ? static_cast<int>(m_server.tray->visibleItems().size()) * inner_h : 0;
            break;
        case ToolType::Button:
            tool.w = t.buttonText.font.textWidth(tool.label) + 2 * (bev + 4);
            break;
        case ToolType::Spacer:
            tool.w = tool.size;
            break;
        default:
            tool.w = 0;
        }
        if (!relative(tool))
            fixed += tool.w + (tool.w > 0 ? bev : 0);
    }
    // the room left: shared by the iconbar and the spacers without a size
    // (fluxbox' RELATIVE items), the first one gets what does not divide
    int rel = 0;
    for (const Tool &tool : m_tools)
        rel += relative(tool);
    int rest = rel ? std::max(0, m_w - fixed - 2 * bev - (rel - 1) * bev) : 0;
    bool first = true;
    for (Tool &tool : m_tools) {
        if (relative(tool)) {
            tool.w = rest / rel + (first ? rest % rel : 0);
            first = false;
        }
        tool.x = x;
        if (tool.w > 0)
            x += tool.w + bev;
    }
    layoutIcons();
}

// The iconbar's buttons: their windows, places, labels, whether a label is
// cut off and where the window's icon goes. Laid out with the tools
// (layoutTools: whenever the toolbar is told that something changed, a
// window came or went among it) and again before a drawing, so what a
// click, a tooltip or _iconbar finds between two drawings (they are at most
// one a frame) is the windows as they are, never one that is gone.
void Toolbar::layoutIcons() {
    m_icons.clear();
    const Tool *bar = nullptr;
    for (const Tool &tl : m_tools)
        if (tl.type == ToolType::Iconbar)
            bar = &tl;
    if (!bar || bar->w <= 0)
        return;
    auto entries = iconEntries();
    if (entries.empty())
        return;
    const ToolbarTheme &t = m_server.theme.toolbar;
    int bev = t.bevelWidth;
    int inner_h = m_h - 2 * bev;
    double scale = m_server.renderScale;
    int tx = bar->x, tw = bar->w;
    int n = static_cast<int>(entries.size());
    std::string align = toLower(m_server.config.scr("iconbar.alignment", "Relative"));
    bool relative = align == "relative" || align == "relativesmart";
    int iw = m_server.config.scrInt("iconbar.iconWidth", 128);
    int each = relative ? tw / n : std::min(iw, tw / n);
    int start = tx;
    if (align == "right")
        start = tx + tw - each * n;
    int pad = std::max(0, m_server.config.scrInt("iconbar.iconTextPadding", 10));
    bool use_pixmap = m_server.config.scrBool("iconbar.usePixmap", true);
    std::vector<std::string> labels;
    for (const IconEntry &e : entries)
        labels.push_back(iconLabel(e));
    // the buttons' widths: equal, or with RelativeSmart in
    // proportion to what each needs, the greedy ones shrunk
    // first (fluxbox' FbTk::Container::repositionItems)
    std::vector<int> widths(n, each);
    if (align == "relativesmart") {
        std::vector<long> demand(n);
        long total = 0;
        for (int i = 0; i < n; ++i) {
            const TextStyle &ts = entries[i].win == m_server.focused ? t.iconFocusedText : t.iconUnfocusedText;
            demand[i] = ts.font.textWidth(labels[i]) + pad + 4 + (use_pixmap ? inner_h : 0);
            total += demand[i];
        }
        long overhead = total - tw;
        if (total > 0 && overhead > n) {
            overhead += n;
            long mean = total / n, thresh = 3 * mean / 2, greed = 0;
            for (long d : demand)
                if (d > thresh)
                    greed += d;
            if (greed > 0)
                for (long &d : demand)
                    if (d > thresh) {
                        long cut = d * overhead / greed;
                        long nd = d > mean + cut ? d - cut : mean;
                        total -= d - nd;
                        d = nd;
                    }
        }
        if (total > 0) {
            int used = 0;
            for (int i = 0; i < n; ++i) {
                widths[i] = static_cast<int>(demand[i] * tw / total);
                used += widths[i];
            }
            // the rounding rest, a pixel each from the left like fluxbox
            for (int i = 0; used < tw; i = (i + 1) % n, ++used)
                ++widths[i];
        }
    } else if (relative) {
        widths[n - 1] = tw - each * (n - 1);
    }
    int ix = start;
    for (int i = 0; i < n; ++i) {
        Icon ic;
        ic.win = entries[i].win;
        ic.client = entries[i].client;
        ic.x = ix;
        ic.w = widths[i];
        ic.label = labels[i];
        ic.focusedLook = (ic.win == m_server.focused && (m_iconGroups || ic.client == ic.win->active())) ||
                         ic.win->flashOn();
        ic.textX = ix;
        ic.textW = ic.w;
        // the window's icon on the left (iconbar.usePixmap)
        if (use_pixmap && ic.w >= 2 * inner_h) {
            int m = std::max(1, inner_h / 8);
            int side = inner_h - 2 * m;
            int left = std::max(m, t.iconBorderWidth + 1);
            int px = static_cast<int>(std::lround(side * scale));
            if (side >= 4 && (ic.client ? ic.client->icon(px) : ic.win->icon(px))) {
                ic.iconX = ix + left;
                ic.iconY = m;
                ic.iconSide = side;
                // the title one gap after the icon, as in the tabs
                // (drawInBox adds its padding before the text)
                int gap = std::max(4, side / 4);
                ic.textX += left + side + gap - (pad / 2 + 2);
                ic.textW -= left + side + gap - (pad / 2 + 2);
            }
        }
        const TextStyle &ts = ic.focusedLook ? t.iconFocusedText : t.iconUnfocusedText;
        ic.cut = !ts.font.fitsIn(ic.label, ic.textW, pad / 2 + 2);
        m_icons.push_back(std::move(ic));
        ix += widths[i];
    }
}

void Toolbar::render() {
    if (m_drawPending)
        return;
    m_drawPending = true;
    if (m_output)
        wlr_output_schedule_frame(m_output->wlr);
}

void Toolbar::drawPending() {
    if (!m_drawPending)
        return;
    m_drawPending = false;
    draw();
}

void Toolbar::draw() {
    if (!m_output || !m_visible)
        return;
    ++m_draws;
    const ToolbarTheme &t = m_server.theme.toolbar;
    int bw = t.borderWidth;
    int W = m_w + 2 * bw, H = m_h + 2 * bw; // laid out as a horizontal one
    double scale = m_server.renderScale;
    int bev = t.bevelWidth;
    int inner_h = m_h - 2 * bev;
    layoutIcons(); // from the windows as they are now
    // at the left and right edge drawn as a horizontal one and turned
    // (toolbar.placement); the pictures (window and tray icons, the
    // speaker) stay upright, turned back around their middle
    double turn = m_edge == Edge::Right ? M_PI / 2 : m_edge == Edge::Left ? -M_PI / 2 : 0;

    m_image->setCorners(m_corners, cornerRadiusNow());
    m_image->draw(physW(), physH(), scale, [&](cairo_t *cr) {
        // the border, and inside it a border's width less round corners (it
        // follows the curve), on the screen before the toolbar is turned
        if (bw > 0) {
            cairo_set_source_rgb(cr, t.borderColor.rf(), t.borderColor.gf(), t.borderColor.bf());
            cairo_paint(cr);
        }
        clipRounded(cr, bw, bw, physW() - 2 * bw, physH() - 2 * bw, m_corners, cornerRadiusNow() - bw);
        if (m_edge == Edge::Right) {
            cairo_translate(cr, H, 0);
            cairo_rotate(cr, M_PI / 2);
        } else if (m_edge == Edge::Left) {
            cairo_translate(cr, 0, W);
            cairo_rotate(cr, -M_PI / 2);
        }
        auto upright = [&](double cx, double cy) {
            if (turn == 0)
                return;
            cairo_translate(cr, cx, cy);
            cairo_rotate(cr, -turn);
            cairo_translate(cr, -cx, -cy);
        };
        t.toolbar.render(cr, bw, bw, m_w, m_h, scale);
        cairo_translate(cr, bw, bw);

        for (size_t ti = 0; ti < m_tools.size(); ++ti) {
            Tool &tool = m_tools[ti];
            if (tool.w <= 0)
                continue;
            int tx = tool.x, ty = bev;
            bool pressed = static_cast<int>(ti) == m_pressedTool;
            switch (tool.type) {
            case ToolType::PrevWorkspace:
            case ToolType::NextWorkspace:
            case ToolType::PrevWindow:
            case ToolType::NextWindow: {
                (pressed ? t.buttonPressed : t.button).render(cr, tx, ty, tool.w, inner_h, scale);
                bool left = tool.type == ToolType::PrevWorkspace || tool.type == ToolType::PrevWindow;
                double s = std::max(3.0, std::floor(inner_h / 3.0));
                double cx = tx + tool.w / 2.0, cy = ty + inner_h / 2.0;
                cairo_set_source_rgb(cr, t.buttonPic.rf(), t.buttonPic.gf(), t.buttonPic.bf());
                if (left) {
                    cairo_move_to(cr, cx - s / 2, cy);
                    cairo_line_to(cr, cx + s / 2, cy - s / 2 - 0.5);
                    cairo_line_to(cr, cx + s / 2, cy + s / 2 + 0.5);
                } else {
                    cairo_move_to(cr, cx + s / 2, cy);
                    cairo_line_to(cr, cx - s / 2, cy - s / 2 - 0.5);
                    cairo_line_to(cr, cx - s / 2, cy + s / 2 + 0.5);
                }
                cairo_close_path(cr);
                cairo_fill(cr);
                break;
            }
            case ToolType::WorkspaceName: {
                // a window on another workspace wants attention: flashes
                // like its iconbar button (the focused button's look)
                bool flash = workspaceFlashOn();
                (flash ? t.iconFocused : t.workspace).render(cr, tx, ty, tool.w, inner_h, scale);
                const TextStyle &ts = flash ? t.iconFocusedText : t.workspaceText;
                ts.font.drawInBox(cr, m_server.workspaceName(m_server.currentWorkspace), tx, ty, tool.w, inner_h,
                                  t.workspaceText.justify, ts.color, bev + 2);
                break;
            }
            case ToolType::SystemTray: {
                if (!m_server.tray)
                    break;
                // icons slightly smaller than the toolbar, sharp at the scale
                int pad = std::max(1, inner_h / 8);
                double side = inner_h - 2 * pad;
                int px = std::max(1, static_cast<int>(std::lround(side * scale)));
                // symbolic icons in the toolbar's text colour (the clock's)
                const double fg[3] = {t.clockText.color.rf(), t.clockText.color.gf(), t.clockText.color.bf()};
                int i = 0;
                for (Tray::Item *item : trayItems()) {
                    if (cairo_surface_t *ic = m_server.tray->iconFor(*item, px, fg)) {
                        double iw = cairo_image_surface_get_width(ic), ih = cairo_image_surface_get_height(ic);
                        double f = std::min(side / iw, side / ih);
                        cairo_save(cr);
                        upright(tx + i * inner_h + pad + side / 2, ty + pad + side / 2);
                        cairo_translate(cr, tx + i * inner_h + pad + (side - iw * f) / 2,
                                        ty + pad + (side - ih * f) / 2);
                        cairo_scale(cr, f, f);
                        cairo_set_source_surface(cr, ic, 0, 0);
                        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
                        cairo_paint(cr);
                        cairo_restore(cr);
                    }
                    ++i;
                }
                break;
            }
            case ToolType::KeyboardLayout: {
                // a button like the arrows (pressed while held): a keyboard
                // symbol and the name in capitals, in the button's picture
                // colour, centred together
                (pressed ? t.buttonPressed : t.button).render(cr, tx, ty, tool.w, inner_h, scale);
                std::string name = layoutLabel(m_server.keyboardLayout);
                int sw = keyboardSymbolWidth(inner_h), gap = inner_h / 4;
                int nw = t.clockText.font.textWidth(name);
                int x0 = tx + (tool.w - (sw + gap + nw)) / 2;
                drawKeyboardSymbol(cr, x0, ty, sw, inner_h, t.buttonPic);
                t.clockText.font.drawInBox(cr, name, x0 + sw + gap, ty, nw + 2, inner_h, Justify::Left, t.buttonPic, 0);
                break;
            }
            case ToolType::Clock: {
                std::string text = clockText();
                m_lastClock = text;
                t.clock.render(cr, tx, ty, tool.w, inner_h, scale);
                m_clockCut = !t.clockText.font.drawInBox(cr, text, tx, ty, tool.w, inner_h, t.clockText.justify,
                                                         t.clockText.color, bev + 2);
                break;
            }
            case ToolType::Volume: {
                // like the clock (styles have no volume tool): a speaker of
                // the icon theme in its text colour, then the level
                t.clock.render(cr, tx, ty, tool.w, inner_h, scale);
                const double fg[3] = {t.clockText.color.rf(), t.clockText.color.gf(), t.clockText.color.bf()};
                int pad = std::max(1, inner_h / 6);
                double side = inner_h - 2 * pad;
                int px = std::max(1, static_cast<int>(std::lround(side * scale)));
                std::string name = volumeIconName();
                char key[96];
                snprintf(key, sizeof key, "%s@%d@%.3f,%.3f,%.3f", name.c_str(), px, fg[0], fg[1], fg[2]);
                if (m_volumeIconKey != key) {
                    m_volumeIconKey = key;
                    m_volumeIcon = loadThemedIcon(name, px, m_server.iconTheme(), {}, fg);
                }
                bool percent = m_server.config.scrBool("toolbar.volumePercent", true);
                int ix = percent ? tx + bev + 2 : tx + static_cast<int>(std::lround((tool.w - side) / 2));
                if (cairo_surface_t *ic = m_volumeIcon.get()) {
                    double iw = cairo_image_surface_get_width(ic), ih = cairo_image_surface_get_height(ic);
                    double f = std::min(side / iw, side / ih);
                    cairo_save(cr);
                    upright(ix + side / 2, ty + pad + side / 2);
                    cairo_translate(cr, ix + (side - iw * f) / 2, ty + pad + (side - ih * f) / 2);
                    cairo_scale(cr, f, f);
                    cairo_set_source_surface(cr, ic, 0, 0);
                    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
                    cairo_paint(cr);
                    cairo_restore(cr);
                }
                std::string text = volumeText();
                m_lastVolume = text + "|" + name;
                int textX = ix + static_cast<int>(side) + pad;
                if (percent)
                    t.clockText.font.drawInBox(cr, text, textX, ty, tx + tool.w - textX, inner_h, Justify::Left,
                                               t.clockText.color, 2);
                break;
            }
            case ToolType::Button: {
                // like fluxbox' button tools: the label on a toolbar button
                (pressed ? t.buttonPressed : t.button).render(cr, tx, ty, tool.w, inner_h, scale);
                t.buttonText.font.drawInBox(cr, tool.label, tx, ty, tool.w, inner_h, t.buttonText.justify,
                                            t.buttonText.color, bev + 2);
                break;
            }
            case ToolType::Spacer:
                break; // room only: the toolbar shows through
            case ToolType::Fps: {
                // drawn like the clock (styles have no fps tool)
                std::string text = fpsText();
                m_lastFps = text;
                t.clock.render(cr, tx, ty, tool.w, inner_h, scale);
                t.clockText.font.drawInBox(cr, text, tx, ty, tool.w, inner_h, t.clockText.justify,
                                           t.clockText.color, bev + 2);
                break;
            }
            case ToolType::Iconbar: {
                // the buttons as layoutIcons placed them
                if (m_icons.empty()) {
                    t.iconEmpty.render(cr, tx, ty, tool.w, inner_h, scale);
                    break;
                }
                std::string align = toLower(m_server.config.scr("iconbar.alignment", "Relative"));
                bool relative = align == "relative" || align == "relativesmart";
                int pad = std::max(0, m_server.config.scrInt("iconbar.iconTextPadding", 10));
                int start = m_icons.front().x, end = m_icons.back().x + m_icons.back().w;
                if (!relative && start > tx)
                    t.iconEmpty.render(cr, tx, ty, start - tx, inner_h, scale);
                for (const Icon &ic : m_icons) {
                    (ic.focusedLook ? t.iconFocused : t.iconUnfocused).render(cr, ic.x, ty, ic.w, inner_h, scale);
                    if (t.iconBorderWidth > 0) {
                        cairo_set_source_rgb(cr, t.iconBorderColor.rf(), t.iconBorderColor.gf(), t.iconBorderColor.bf());
                        cairo_set_line_width(cr, t.iconBorderWidth);
                        cairo_rectangle(cr, ic.x + t.iconBorderWidth / 2.0, ty + t.iconBorderWidth / 2.0,
                                        ic.w - t.iconBorderWidth, inner_h - t.iconBorderWidth);
                        cairo_stroke(cr);
                    }
                    if (ic.iconSide > 0) {
                        int px = static_cast<int>(std::lround(ic.iconSide * scale));
                        if (cairo_surface_t *pic = ic.client ? ic.client->icon(px) : ic.win->icon(px)) {
                            cairo_save(cr);
                            upright(ic.iconX + ic.iconSide / 2.0, ty + ic.iconY + ic.iconSide / 2.0);
                            paintIcon(cr, pic, ic.iconX, ty + ic.iconY, ic.iconSide);
                            cairo_restore(cr);
                        }
                    }
                    const TextStyle &ts = ic.focusedLook ? t.iconFocusedText : t.iconUnfocusedText;
                    ts.font.drawInBox(cr, ic.label, ic.textX, ty, ic.textW, inner_h, ts.justify, ts.color, pad / 2 + 2);
                }
                if (align == "left" && end < tx + tool.w)
                    t.iconEmpty.render(cr, end, ty, tx + tool.w - end, inner_h, scale);
                break;
            }
            default:
                break;
            }
        }
    });
    int alpha = m_server.config.scrInt("toolbar.alpha", 255);
    m_image->setOpacity(std::clamp(alpha, 0, 255) / 255.0f);
    wlr_scene_rect_set_size(m_dimRect, physW(), physH());
    wlr_scene_node_raise_to_top(&m_dimRect->node);
}

wlr_box Toolbar::box() const { return {tree->node.x, tree->node.y, physW(), physH()}; }

static int64_t nowMs() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return int64_t(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
}

void Toolbar::armDim() {
    if (m_dimAfterMs > 0)
        wl_event_source_timer_update(m_dimTimer, static_cast<int>(std::min<int64_t>(m_dimAfterMs, INT32_MAX)));
}

void Toolbar::fadeTo(double dark, int64_t ms) {
    dark = std::clamp(dark, 0.0, 1.0);
    if (dark == m_dimTo && (m_dim == dark || m_fadeMs > 0))
        return; // there or on the way
    m_dimFrom = m_dim;
    m_dimTo = dark;
    m_fadeStart = nowMs();
    m_fadeMs = ms;
    fadeStep();
}

// Only the rectangle's alpha changes: no new toolbar image, the scene
// damages just the toolbar. Steps of ~8 ms, eased, look smooth at any
// refresh rate.
void Toolbar::fadeStep() {
    m_dim = fadeValue(m_dimFrom, m_dimTo, nowMs() - m_fadeStart, m_fadeMs);
    applyDim();
    if (m_dim != m_dimTo)
        wl_event_source_timer_update(m_fadeTimer, 8);
    else
        m_fadeMs = 0;
}

void Toolbar::applyDim() {
    const float c[4] = {0, 0, 0, static_cast<float>(m_dim)};
    wlr_scene_rect_set_color(m_dimRect, c);
    wlr_scene_node_set_enabled(&m_dimRect->node, m_dim > 0.002);
}

void Toolbar::update() {
    if (!m_output)
        return;
    layoutTools();
    render();
    m_server.refreshTooltipSoon(); // buttons came, went or changed under the pointer
}

bool Toolbar::hasTool(ToolType tt) const {
    for (const Tool &t : m_tools)
        if (t.type == tt)
            return true;
    return false;
}

std::string Toolbar::volumeText() const {
    if (!hasTool(ToolType::Volume))
        return {};
    const std::optional<AudioLevel> *o = m_server.audio ? &m_server.audio->output() : nullptr;
    if (!o || !*o)
        return "--";
    return formatNumber(m_server.config.scr("toolbar.volumeFormat", "%d%%"), (*o)->percent);
}

std::string Toolbar::volumeIconName() const {
    if (!hasTool(ToolType::Volume))
        return {};
    return fbwl::volumeIconName(m_server.audio ? m_server.audio->output() : std::nullopt);
}

bool Toolbar::volumeToolBox(int &x, int &w) const {
    for (const Tool &t : m_tools)
        if (t.type == ToolType::Volume) {
            x = t.x;
            w = t.w;
            return true;
        }
    return false;
}

void Toolbar::volumeChanged() {
    if (!m_visible || !m_output || !hasTool(ToolType::Volume))
        return;
    if (volumeText() + "|" + volumeIconName() != m_lastVolume)
        render();
}

bool Toolbar::scrollAt(double lx, double ly, int steps) {
    if (steps == 0 || !contains(lx, ly))
        return false;
    int ti = toolAt(lx, ly);
    if (ti < 0 || m_tools[ti].type != ToolType::Volume || !m_server.audio)
        return false;
    m_server.audio->changeVolume({true, -steps * 5}); // up: louder
    return true;
}

std::string Toolbar::fpsText() const {
    for (const Tool &t : m_tools)
        if (t.type == ToolType::Fps)
            return formatNumber(m_server.config.scr("toolbar.fpsFormat", "%d fps"), m_fps);
    return {};
}

void Toolbar::updateEachSecond() {
    if (!m_visible || !m_output)
        return;
    bool has_clock = false, has_fps = false;
    for (auto &t : m_tools) {
        has_clock |= t.type == ToolType::Clock;
        has_fps |= t.type == ToolType::Fps;
    }
    if (has_fps) {
        // the frames since the last count, per second of time between
        uint32_t now = m_server.nowMsec();
        uint64_t frames = m_output->frames;
        if (m_fpsAtMs && now > m_fpsAtMs && frames >= m_fpsFrames)
            m_fps = static_cast<int>((frames - m_fpsFrames) * 1000 / (now - m_fpsAtMs));
        m_fpsFrames = frames;
        m_fpsAtMs = now;
    }
    if ((has_clock && clockText() != m_lastClock) || (has_fps && fpsText() != m_lastFps))
        render();
}

bool Toolbar::contains(double lx, double ly) const {
    if (!m_visible || !m_output || !tree->node.enabled)
        return false;
    int nx, ny;
    wlr_scene_node_coords(&tree->node, &nx, &ny);
    return lx >= nx && lx < nx + physW() && ly >= ny && ly < ny + physH();
}

int Toolbar::toolAt(double lx, double ly) const {
    double x = along(lx, ly);
    for (size_t i = 0; i < m_tools.size(); ++i)
        if (m_tools[i].w > 0 && x >= m_tools[i].x && x < m_tools[i].x + m_tools[i].w)
            return static_cast<int>(i);
    return -1;
}

Tray::Item *Toolbar::trayItemAt(double lx, double ly) const {
    if (!m_server.tray || !contains(lx, ly))
        return nullptr;
    int ti = toolAt(lx, ly);
    if (ti < 0 || m_tools[ti].type != ToolType::SystemTray)
        return nullptr;
    int bev = m_server.theme.toolbar.bevelWidth;
    int inner_h = std::max(1, m_h - 2 * bev);
    int i = static_cast<int>(std::floor((along(lx, ly) - m_tools[ti].x) / inner_h));
    auto items = trayItems();
    return i >= 0 && i < static_cast<int>(items.size()) ? items[i] : nullptr;
}

std::string Toolbar::describeTrayIcons() const {
    std::string out;
    if (!m_server.tray || !m_visible)
        return out;
    int bev = m_server.theme.toolbar.bevelWidth;
    int inner_h = std::max(1, m_h - 2 * bev);
    for (const Tool &tool : m_tools) {
        if (tool.type != ToolType::SystemTray || tool.w <= 0)
            continue;
        int i = 0;
        for (Tray::Item *item : trayItems()) {
            wlr_box r = toolRect(tool.x + i * inner_h, inner_h);
            out += item->key + "\t" + std::to_string(r.x) + "," + std::to_string(r.y) + "," + std::to_string(r.width) +
                   "x" + std::to_string(r.height) + "\t" + item->id + "\n";
            ++i;
        }
    }
    return out;
}

Window *Toolbar::windowAt(double lx, double ly) const {
    if (!contains(lx, ly))
        return nullptr;
    double x = along(lx, ly);
    for (const Icon &ic : m_icons)
        if (x >= ic.x && x < ic.x + ic.w)
            return ic.win;
    return nullptr;
}

Client *Toolbar::clientAt(double lx, double ly) const {
    if (!contains(lx, ly))
        return nullptr;
    double x = along(lx, ly);
    for (const Icon &ic : m_icons)
        if (x >= ic.x && x < ic.x + ic.w)
            return ic.client;
    return nullptr;
}

bool Toolbar::tooltipAt(double lx, double ly, const void *&key, std::string &text) const {
    if (!m_visible || m_hidden || !contains(lx, ly))
        return false;
    double x = along(lx, ly);
    // the workspace name while windows elsewhere want attention: which
    int ti = toolAt(lx, ly);
    if (ti >= 0 && m_tools[ti].type == ToolType::WorkspaceName) {
        text = attentionText();
        if (text.empty())
            return false;
        key = &m_tools[ti];
        return true;
    }
    for (const Icon &ic : m_icons)
        if (x >= ic.x && x < ic.x + ic.w) {
            if (!ic.cut)
                return false;
            key = ic.client ? static_cast<const void *>(ic.client) : ic.win;
            text = ic.label;
            return true;
        }
    return false;
}

// _iconbar: the buttons in order: title, focused, minimized, x and width
// (along the toolbar: its length), the box on the screen
std::string Toolbar::describeIconbar() const {
    std::string out;
    if (!m_visible)
        return out;
    for (const Icon &ic : m_icons) {
        bool foc = ic.win == m_server.focused && (m_iconGroups || ic.client == ic.win->active());
        wlr_box r = toolRect(ic.x, ic.w);
        out += iconLabel({ic.win, ic.client}) + "\tfocused=" + (foc ? "1" : "0") +
               "\tmin=" + (ic.win->minimized ? "1" : "0") + "\tx=" + std::to_string(r.x) +
               "\tw=" + std::to_string(ic.w) + "\tbox=" + std::to_string(r.x) + "," + std::to_string(r.y) + "," +
               std::to_string(r.width) + "x" + std::to_string(r.height) + "\n";
    }
    return out;
}

bool Toolbar::button(double lx, double ly, int btn, bool pressed) {
    if (!contains(lx, ly)) {
        if (!pressed && m_pressedTool >= 0) {
            m_pressedTool = -1;
            render();
        }
        return false;
    }
    int ti = toolAt(lx, ly);
    if (pressed) {
        m_downTool = ti;
        m_downBtn = btn;
        if (ti >= 0) {
            ToolType tt = m_tools[ti].type;
            bool arrow = tt == ToolType::PrevWorkspace || tt == ToolType::NextWorkspace ||
                         tt == ToolType::PrevWindow || tt == ToolType::NextWindow || tt == ToolType::KeyboardLayout;
            if ((arrow && btn == 1) || tt == ToolType::Button) {
                m_pressedTool = ti;
                render();
            }
        }
        return true;
    }
    // a system tray icon: its application decides (on release, like a button)
    if (ti >= 0 && m_tools[ti].type == ToolType::SystemTray) {
        if (!pressed)
            if (Tray::Item *item = trayItemAt(lx, ly))
                m_server.tray->click(*item, btn, static_cast<int>(lx), static_cast<int>(ly));
        return true;
    }
    // release
    bool was_pressed = m_pressedTool >= 0 && m_pressedTool == ti;
    if (m_pressedTool >= 0) {
        m_pressedTool = -1;
        render();
    }
    // pressed and released on the same tool with the same button
    bool clicked = m_downTool == ti && m_downBtn == btn;
    m_downTool = -1;
    // the toolbar's menu (fluxbox: a right click where the tool has none of
    // its own: an empty part of the iconbar, the clock, the arrows)
    auto toolbarMenu = [&] {
        if (clicked && btn == 3)
            m_server.showTrayMenu(buildToolbarMenu(m_server), static_cast<int>(lx), static_cast<int>(ly));
    };
    if (ti < 0) {
        toolbarMenu();
        return true;
    }
    ToolType tt = m_tools[ti].type;
    if (tt == ToolType::Button) {
        // like fluxbox' button tools: the command of that mouse button;
        // the right one without one: the toolbar menu
        std::shared_ptr<Command> cmd =
            btn >= 1 && btn <= static_cast<int>(m_tools[ti].commands.size()) ? m_tools[ti].commands[btn - 1] : nullptr;
        if (clicked && cmd) {
            CmdContext ctx;
            ctx.fromMouse = true;
            ctx.button = btn;
            ctx.x = lx;
            ctx.y = ly;
            cmd->execute(m_server, ctx); // it may reconfigure the toolbar: nothing of it after this
        } else if (!cmd) {
            toolbarMenu();
        }
        return true;
    }
    if (btn == 1 && was_pressed && tt != ToolType::KeyboardLayout) {
        if (tt == ToolType::PrevWorkspace)
            m_server.nextWorkspace(-1, true);
        else if (tt == ToolType::NextWorkspace)
            m_server.nextWorkspace(1, true);
        else if (tt == ToolType::PrevWindow)
            m_server.cycleWindows(-1, "static groups", "(workspace=[current])");
        else if (tt == ToolType::NextWindow)
            m_server.cycleWindows(1, "static groups", "(workspace=[current])");
        return true;
    }
    if (tt == ToolType::Iconbar) {
        Window *w = windowAt(lx, ly);
        FBWL_TRACE(Focus, "focus: iconbar button %d on %s%s%s", btn, w ? "\"" : "", w ? w->title().c_str() : "none",
                   w ? "\"" : "");
        if (!w) {
            toolbarMenu();
            return true;
        }
        Client *c = clientAt(lx, ly);
        if (btn == 1) {
            // a button of a tab that is not the active one (without
            // {groups}): show and focus that tab
            bool other_tab = c && c != w->active();
            if (w->minimized || w != m_server.focused || other_tab) {
                if (other_tab)
                    w->activateClient(c);
                w->deiconify(true);
            } else {
                w->iconify();
            }
        } else if (btn == 3) {
            m_server.showWindowMenu(w, static_cast<int>(lx), static_cast<int>(ly), false);
        } else if (btn == 2) {
            w->lower();
        }
    } else if (tt == ToolType::KeyboardLayout) {
        // the left button: the layouts to choose from (two clicks, no
        // switch by mistake); the right: the toolbar menu, like the clock
        if (clicked && btn == 1)
            m_server.showTrayMenu(buildKeyboardLayoutMenu(m_server), static_cast<int>(lx), static_cast<int>(ly));
        else
            toolbarMenu();
    } else if (tt == ToolType::Volume) {
        // left: the slider; right: the volume menu; middle: mute
        if (clicked && btn == 1) {
            const Tool &t = m_tools[ti];
            m_server.showVolumeSlider(toolRect(t.x, t.w, true), static_cast<int>(lx), static_cast<int>(ly),
                                      vertical());
        } else if (clicked && btn == 3) {
            m_server.showTrayMenu(buildVolumeMenu(m_server), static_cast<int>(lx), static_cast<int>(ly));
        } else if (clicked && btn == 2 && m_server.audio) {
            m_server.audio->toggleMute(false);
        }
    } else if (tt == ToolType::WorkspaceName) {
        // like fluxbox' ToolFactory: left the previous workspace, right the next
        if (clicked && btn == 1)
            m_server.nextWorkspace(-1, true);
        else if (clicked && btn == 3)
            m_server.nextWorkspace(1, true);
    } else {
        toolbarMenu();
    }
    return true;
}

void Toolbar::motion(double lx, double ly) {
    // dimming: back at once with the pointer over it, dims again after
    // dimAfter once it left
    bool inside = contains(lx, ly);
    if (inside != m_pointerInside) {
        m_pointerInside = inside;
        // toolbar.autoRaise: above the dock layer while the pointer is on it,
        // back in its own when it leaves (fluxbox)
        if (m_autoRaise)
            setRaised(inside);
        if (inside) {
            wl_event_source_timer_update(m_dimTimer, 0);
            fadeTo(0, 150);
        } else {
            armDim();
        }
    }
    if (!m_autoHide || !m_output)
        return;
    if (m_hidden && contains(lx, ly)) {
        setHidden(false);
    } else if (!m_hidden && !contains(lx, ly)) {
        if (!m_hideTimer)
            m_hideTimer = wl_event_loop_add_timer(m_server.loop, [](void *d) -> int {
                auto *t = static_cast<Toolbar *>(d);
                double cx = t->m_server.cursor->x, cy = t->m_server.cursor->y;
                if (!t->contains(cx, cy))
                    t->setHidden(true);
                return 0;
            }, this);
        wl_event_source_timer_update(m_hideTimer, std::max(1, m_server.config.integer("session.autoRaiseDelay", 250)));
    }
}

void Toolbar::leave() {}

// The keyboard layout button's symbol: a keyboard (outline, two rows of
// keys, the space bar), drawn like the arrows so it is sharp at any scale.
int Toolbar::keyboardSymbolWidth(int h) { return std::max(8, h * 5 / 6); }

void Toolbar::drawKeyboardSymbol(cairo_t *cr, double x, double y, int w, int h, const Color &c) {
    double kh = std::max(5.0, std::round(h * 0.5)); // the keyboard's height
    double top = y + std::round((h - kh) / 2), lw = std::max(1.0, std::round(h / 14.0));
    cairo_save(cr);
    cairo_set_source_rgb(cr, c.rf(), c.gf(), c.bf());
    cairo_set_line_width(cr, lw);
    cairo_rectangle(cr, x + lw / 2, top + lw / 2, w - lw, kh - lw);
    cairo_stroke(cr);
    // two rows of keys and the space bar inside
    double inner = w - 4 * lw, key = std::max(1.0, std::floor(inner / 9)), step = inner / 5;
    double row1 = top + kh * 0.28, row2 = top + kh * 0.50, bar = top + kh * 0.72;
    for (int i = 0; i < 5; ++i) {
        double kx = x + 2 * lw + i * step + (step - key) / 2;
        cairo_rectangle(cr, kx, row1 - key / 2, key, key);
        cairo_rectangle(cr, kx, row2 - key / 2, key, key);
    }
    cairo_rectangle(cr, x + 2 * lw + step, bar - key / 2, 3 * step, key);
    cairo_fill(cr);
    cairo_restore(cr);
}

std::string Toolbar::layoutLabel(uint32_t index) const {
    std::string n = m_server.keyboardLayoutName(index);
    for (char &c : n)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return n;
}

int Toolbar::styleHeight() const {
    const auto &t = m_server.theme.toolbar;
    return t.effectiveHeight() - 2 * t.bevelWidth;
}

void Toolbar::setRaised(bool above) {
    if (above == m_raised)
        return;
    m_raised = above;
    wlr_scene_node_reparent(&tree->node, m_server.treeFor(above ? Layer::AboveDock : m_layer));
    wlr_scene_node_raise_to_top(&tree->node);
}

} // namespace fbwl
