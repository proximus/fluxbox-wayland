// Slit.cc - fluxbox' slit for X11 dock apps.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Slit.hh"
#include "Corners.hh"
#include "Client.hh"
#include "Output.hh"
#include "StringUtil.hh"

#include <algorithm>
#include <fstream>
#include <sstream>

namespace fbwl {

Slit::Slit(Server &s) : m_server(s) {
    tag = {NodeTag::Slit, this};
    tree = wlr_scene_tree_create(s.treeFor(Layer::Dock));
    tree->node.data = &tag;
    m_frame = std::make_unique<SceneImage>(tree);
    m_frame->node()->data = &tag;
    m_itemsTree = wlr_scene_tree_create(tree);
    wlr_scene_node_set_enabled(&tree->node, false);
    readList();
    reconfigure();
}

Slit::~Slit() {
    if (m_hideTimer)
        wl_event_source_remove(m_hideTimer);
    // the dock apps' trees belong to their clients: give them back
    for (Client *c : m_clients)
        if (c->tree)
            wlr_scene_node_reparent(&c->tree->node, m_server.stagingTree);
    m_frame.reset();
    wlr_scene_node_destroy(&tree->node);
}

void Slit::reconfigure() {
    Config &c = m_server.config;
    SlitPlacement p = SlitPlacement::RightBottom;
    parseSlitPlacement(c.scr("slit.placement", "RightBottom"), p);
    m_placement = p;
    Layer l = Layer::Dock;
    parseLayer(c.scr("slit.layer", "Dock"), l);
    m_layer = l;
    wlr_scene_node_reparent(&tree->node, m_server.treeFor(l));
    m_autoHide = c.scrBool("slit.autoHide", false);
    m_autoRaise = c.scrBool("slit.autoRaise", false);
    m_raised = false;
    if (m_autoRaise && m_pointerInside)
        setRaised(true);
    m_maxOver = c.scrBool("slit.maxOver", false);
    m_alpha = std::clamp(c.scrInt("slit.alpha", 255), 0, 255);
    if (!m_autoHide)
        m_hidden = false;
    arrange();
}

std::string Slit::nameOf(const Client *c) const {
    // fluxbox' slitlist names a dock app by its WM_CLASS instance
    std::string n = c->instanceName();
    return n.empty() ? c->appId() : n;
}

void Slit::readList() {
    m_list.clear();
    std::string path = m_server.config.pathOf("session.slitlistFile", "slitlist");
    bool ok = false;
    std::string text = readFile(path, &ok);
    if (!ok)
        return;
    for (const auto &line : split(text, '\n'))
        if (!trim(line).empty())
            m_list.push_back(trim(line));
}

void Slit::saveList() {
    std::string path = m_server.config.pathOf("session.slitlistFile", "slitlist");
    std::ofstream f(path);
    if (!f) {
        wlr_log(WLR_ERROR, "slit: cannot write %s", path.c_str());
        return;
    }
    for (const auto &n : m_list)
        f << n << "\n";
}

void Slit::sortByList() {
    auto rank = [this](Client *c) {
        auto it = std::find(m_list.begin(), m_list.end(), nameOf(c));
        return it == m_list.end() ? m_list.size() : size_t(it - m_list.begin());
    };
    std::stable_sort(m_clients.begin(), m_clients.end(), [&](Client *a, Client *b) { return rank(a) < rank(b); });
}

void Slit::add(Client *c) {
    if (has(c))
        return;
    wlr_log(WLR_INFO, "slit: dock app %s", nameOf(c).c_str());
    m_clients.push_back(c);
    // a new name goes to the end of the list (like fluxbox)
    if (std::find(m_list.begin(), m_list.end(), nameOf(c)) == m_list.end()) {
        m_list.push_back(nameOf(c));
        saveList();
    }
    sortByList();
    wlr_scene_node_reparent(&c->tree->node, m_itemsTree);
    wlr_scene_node_set_enabled(&c->tree->node, true);
    arrange();
    m_server.arrangeOutputs(); // the reserved space changed
}

void Slit::remove(Client *c) {
    auto it = std::find(m_clients.begin(), m_clients.end(), c);
    if (it == m_clients.end())
        return;
    m_clients.erase(it);
    if (c->tree)
        wlr_scene_node_reparent(&c->tree->node, m_server.stagingTree);
    arrange();
    m_server.arrangeOutputs();
}

bool Slit::has(const Client *c) const { return std::find(m_clients.begin(), m_clients.end(), c) != m_clients.end(); }

std::vector<Client *> Slit::clients() const { return m_clients; }

void Slit::clientResized(Client *c) {
    if (has(c)) {
        SlitGeometry before = m_geom;
        arrange();
        if (!(before.frame == m_geom.frame))
            m_server.arrangeOutputs();
    }
}

void Slit::cycle(Client *c, int dir) {
    auto it = std::find(m_clients.begin(), m_clients.end(), c);
    if (it == m_clients.end() || m_clients.size() < 2)
        return;
    size_t i = it - m_clients.begin();
    size_t j = (i + m_clients.size() + (dir < 0 ? -1 : 1)) % m_clients.size();
    std::swap(m_clients[i], m_clients[j]);
    // the list follows the new order
    std::vector<std::string> order;
    for (Client *k : m_clients)
        order.push_back(nameOf(k));
    for (const auto &n : m_list)
        if (std::find(order.begin(), order.end(), n) == order.end())
            order.push_back(n);
    m_list = order;
    saveList();
    arrange();
}

void Slit::arrange() {
    int head = m_server.config.scrInt("slit.onhead", 0);
    m_output = m_server.outputByIndex(std::max(0, head - 1)); // 0 and 1: the first
    if (!m_output)
        m_output = m_server.primaryOutput();
    if (!m_output || m_output->box.width <= 0 || m_clients.empty()) {
        m_geom = SlitGeometry{};
        m_reserve = false;
        wlr_scene_node_set_enabled(&tree->node, false);
        return;
    }
    const SlitTheme &t = m_server.theme.slit;
    std::vector<std::pair<int, int>> sizes;
    for (Client *c : m_clients)
        sizes.push_back({std::max(1, c->width()), std::max(1, c->height())});
    wlr_box ob = m_output->box;
    m_geom = layoutSlit(m_placement, {ob.x, ob.y, ob.width, ob.height}, sizes, t.borderWidth, t.bevelWidth);
    m_reserve = !m_maxOver && !m_autoHide;
    wlr_scene_node_set_enabled(&tree->node, true);
    for (size_t i = 0; i < m_clients.size(); ++i) {
        Client *c = m_clients[i];
        const SlitRect &r = m_geom.items[i];
        wlr_scene_node_set_position(&c->tree->node, r.x - m_geom.frame.x, r.y - m_geom.frame.y);
        // X11 learns where it is (its pointer coordinates, menus it opens)
        c->configure(r.x, r.y, r.w, r.h);
    }
    setHidden(m_autoHide && m_hidden);
    render();
}

void Slit::render() {
    const SlitTheme &t = m_server.theme.slit;
    int W = m_geom.frame.w, H = m_geom.frame.h, bw = t.borderWidth;
    if (W <= 0 || H <= 0)
        return;
    double scale = m_server.renderScale;
    // its round corners (slit.roundCorners, else slit.shaped's away from the
    // screen's edges); the dock apps (gkrellm fills the slit to its edge) cut
    // with them where the server rounds program pictures, the slit's inside
    // a border's width less round
    unsigned corners = roundCorners();
    double radius = cornerRadius(W, H, t.cornerRadius);
    m_frame->setCorners(corners, radius);
#ifdef FBWL_ROUNDED_CLIP
    if (corners && m_server.roundsContent()) {
        const unsigned bits[4] = {CornerTopLeft, CornerTopRight, CornerBottomRight, CornerBottomLeft};
        float inner[4];
        for (int i = 0; i < 4; ++i)
            inner[i] = corners & bits[i] ? static_cast<float>(std::max(0.0, radius - bw)) : 0.0f;
        wlr_box box = {bw, bw, W - 2 * bw, H - 2 * bw}; // the items' tree is at the slit's origin
        wlr_scene_tree_set_rounded_clip(m_itemsTree, &box, inner);
    } else {
        wlr_scene_tree_set_rounded_clip(m_itemsTree, nullptr, nullptr);
    }
#endif
    m_frame->draw(W, H, scale, [&](cairo_t *cr) {
        if (bw > 0) {
            cairo_set_source_rgb(cr, t.borderColor.rf(), t.borderColor.gf(), t.borderColor.bf());
            cairo_paint(cr);
        }
        clipRounded(cr, bw, bw, W - 2 * bw, H - 2 * bw, corners, radius - bw); // the border along the curve
        t.texture.render(cr, bw, bw, W - 2 * bw, H - 2 * bw, scale);
    });
    float a = m_alpha / 255.0f;
    m_frame->setOpacity(a);
    // the dock apps too, like fluxbox' slit.alpha
    wlr_scene_node_for_each_buffer(&m_itemsTree->node, [](wlr_scene_buffer *b, int, int, void *d) {
        wlr_scene_buffer_set_opacity(b, *static_cast<float *>(d));
    }, &a);
    wlr_scene_node_raise_to_top(&m_itemsTree->node);
}

unsigned Slit::roundCorners() const {
    const SlitTheme &t = m_server.theme.slit;
    if (t.cornersSet)
        return t.corners;
    return t.shaped ? cornersOffEdges(slitPlacementName(m_placement)) : 0;
}

void Slit::setHidden(bool hidden) {
    m_hidden = hidden;
    const SlitRect &r = hidden ? m_geom.hidden : m_geom.frame;
    wlr_scene_node_set_position(&tree->node, r.x, r.y);
}

bool Slit::contains(double lx, double ly) const {
    if (!tree->node.enabled || m_geom.frame.w <= 0)
        return false;
    const SlitRect &r = m_hidden ? m_geom.hidden : m_geom.frame;
    return lx >= r.x && lx < r.x + r.w && ly >= r.y && ly < r.y + r.h;
}

void Slit::motion(double lx, double ly) {
    if (m_clients.empty())
        return;
    bool inside = contains(lx, ly);
    if (inside != m_pointerInside) {
        m_pointerInside = inside;
        // slit.autoRaise: above the dock layer while the pointer is on it,
        // back in its own when it leaves (fluxbox)
        if (m_autoRaise)
            setRaised(inside);
    }
    if (!m_autoHide)
        return;
    if (m_hidden && contains(lx, ly)) {
        setHidden(false);
    } else if (!m_hidden && !contains(lx, ly)) {
        if (!m_hideTimer)
            m_hideTimer = wl_event_loop_add_timer(m_server.loop, [](void *d) -> int {
                auto *sl = static_cast<Slit *>(d);
                if (sl->m_autoHide && !sl->contains(sl->m_server.cursor->x, sl->m_server.cursor->y))
                    sl->setHidden(true);
                return 0;
            }, this);
        wl_event_source_timer_update(m_hideTimer, std::max(1, m_server.config.integer("session.autoRaiseDelay", 250)));
    }
}

void Slit::setRaised(bool above) {
    if (above == m_raised)
        return;
    m_raised = above;
    wlr_scene_node_reparent(&tree->node, m_server.treeFor(above ? Layer::AboveDock : m_layer));
    wlr_scene_node_raise_to_top(&tree->node);
}

void Slit::toggleAbove() {
    bool above = tree->node.parent == m_server.treeFor(Layer::AboveDock);
    wlr_scene_node_reparent(&tree->node, m_server.treeFor(above ? m_layer : Layer::AboveDock));
    wlr_scene_node_raise_to_top(&tree->node);
}

void Slit::toggleHidden() {
    // like fluxbox: hidden at its edge until shown again, auto hide or not
    setHidden(!m_hidden);
}

std::string Slit::describe() const {
    std::ostringstream o;
    const SlitRect &r = m_hidden ? m_geom.hidden : m_geom.frame;
    o << "visible=" << (tree->node.enabled ? 1 : 0) << "\tplacement=" << slitPlacementName(m_placement)
      << "\tlayer=" << layerName(m_layer) << "\traised=" << (m_raised ? 1 : 0) << "\thidden=" << (m_hidden ? 1 : 0) << "\tgeom=" << r.x << "," << r.y
      << "," << r.w << "x" << r.h << "\n";
    for (size_t i = 0; i < m_clients.size() && i < m_geom.items.size(); ++i) {
        const SlitRect &it = m_geom.items[i];
        o << nameOf(m_clients[i]) << "\t" << it.x << "," << it.y << "," << it.w << "x" << it.h << "\n";
    }
    return o.str();
}

} // namespace fbwl
