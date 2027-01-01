// Placement.cc - initial window placement strategies.
//
// Implements fluxbox' RowSmartPlacement, ColSmartPlacement,
// RowMinOverlapPlacement, ColMinOverlapPlacement, CascadePlacement and
// UnderMousePlacement (session.screen0.windowPlacement) together with the
// row/col placement directions.
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Placement.hh"
#include "Client.hh"
#include "Output.hh"
#include "Server.hh"
#include "StringUtil.hh"
#include "Trace.hh"
#include "Window.hh"

#include <algorithm>
#include <climits>
#include <set>

namespace fbwl {

namespace {

long overlapArea(const wlr_box &a, const wlr_box &b) {
    int x1 = std::max(a.x, b.x), y1 = std::max(a.y, b.y);
    int x2 = std::min(a.x + a.width, b.x + b.width), y2 = std::min(a.y + a.height, b.y + b.height);
    if (x2 <= x1 || y2 <= y1)
        return 0;
    return long(x2 - x1) * long(y2 - y1);
}

struct Candidate {
    int x, y;
    long overlap;
};

void clampInto(Window *w, const wlr_box &area) {
    int fw = w->frameWidth(), fh = w->frameHeight();
    int nx = std::clamp(w->x, area.x, std::max(area.x, area.x + area.width - fw));
    int ny = std::clamp(w->y, area.y, std::max(area.y, area.y + area.height - fh));
    w->move(nx, ny);
}

} // namespace

// places it; what decided, for FBWL_TRACE=place
std::string placeBy(Server &s, Window *w) {
    Client *c = w->active();
    Output *o = nullptr;
    if (Window *p = w->transientParent())
        o = s.outputForWindow(p);
    if (!o)
        o = s.cursorOutput();
    if (!o)
        o = s.primaryOutput();
    if (!o) {
        w->move(0, 0);
        return "no monitor: 0,0";
    }
    wlr_box area = s.usableArea(o);
    int fw = w->frameWidth(), fh = w->frameHeight();

    // Never larger than the usable area
    if (fw > area.width || fh > area.height) {
        int nw = std::min(w->w, area.width - (fw - w->w));
        int nh = std::min(w->h, area.height - (fh - w->h));
        w->resizeClient(std::max(1, nw), std::max(1, nh));
        fw = w->frameWidth();
        fh = w->frameHeight();
    }

    // transients are centred over their parent
    if (Window *p = w->transientParent()) {
        wlr_box pb = p->frameBox();
        w->move(pb.x + (pb.width - fw) / 2, pb.y + (pb.height - fh) / 2);
        clampInto(w, area);
        std::string whose = c && !c->ownParent() ? " (the apps file's [Parent])" : "";
        return "centred over its parent \"" + p->title() + "\"" + whose + " at " + std::to_string(pb.x) + "," +
               std::to_string(pb.y) + " " + std::to_string(pb.width) + "x" + std::to_string(pb.height);
    }
    // X11 clients asking for an explicit position get it
    if (c) {
        SizeHints sh = c->sizeHints();
        if (sh.hasPosition && (sh.x != 0 || sh.y != 0)) {
            w->move(sh.x - w->frame->left, sh.y - w->frame->top);
            w->ensureOnScreen();
            return "the position it asks for (X11)";
        }
        if (c->isSplash() || (c->isDialog() && !c->transientFor())) {
            w->center(area);
            return c->isSplash() ? "a splash screen: centred" : "a dialog without a parent: centred";
        }
    }

    std::string strategy = toLower(s.config.scr("windowPlacement", "RowSmartPlacement"));
    bool rtl = toLower(s.config.scr("rowPlacementDirection", "LeftToRight")) == "righttoleft";
    bool btt = toLower(s.config.scr("colPlacementDirection", "TopToBottom")) == "bottomtotop";

    if (strategy == "undermouseplacement") {
        w->move(static_cast<int>(s.cursor->x) - fw / 2, static_cast<int>(s.cursor->y) - fh / 2);
        clampInto(w, area);
        return "UnderMousePlacement";
    }
    if (strategy == "centerplacement") {
        w->center(area);
        return "CenterPlacement";
    }

    std::vector<wlr_box> others;
    for (Window *o2 : s.windows) {
        if (o2 == w || !o2->isVisible() || o2->layer == Layer::Desktop)
            continue;
        others.push_back(o2->frameBox());
    }

    if (strategy == "cascadeplacement") {
        static int cascade = 0;
        int step = std::max(16, s.theme.window.effectiveTitleHeight() + 2);
        int nx = area.x + cascade * step, ny = area.y + cascade * step;
        if (nx + fw > area.x + area.width || ny + fh > area.y + area.height) {
            cascade = 0;
            nx = area.x;
            ny = area.y;
        }
        ++cascade;
        w->move(nx, ny);
        return "CascadePlacement";
    }

    bool col = strategy.rfind("col", 0) == 0;
    bool min_overlap = strategy.find("minoverlap") != std::string::npos;

    std::set<int> xs = {area.x, area.x + area.width - fw};
    std::set<int> ys = {area.y, area.y + area.height - fh};
    for (const wlr_box &b : others) {
        xs.insert(b.x + b.width);
        xs.insert(b.x - fw);
        ys.insert(b.y + b.height);
        ys.insert(b.y - fh);
    }
    std::vector<Candidate> cands;
    for (int x : xs) {
        if (x < area.x || x + fw > area.x + area.width)
            continue;
        for (int y : ys) {
            if (y < area.y || y + fh > area.y + area.height)
                continue;
            wlr_box cand{x, y, fw, fh};
            long ov = 0;
            for (const wlr_box &b : others)
                ov += overlapArea(cand, b);
            cands.push_back({x, y, ov});
        }
    }
    if (cands.empty()) {
        w->move(area.x, area.y);
        return strategy + ": no room, the area's top left";
    }
    auto better = [&](const Candidate &a, const Candidate &b) {
        if (min_overlap && a.overlap != b.overlap)
            return a.overlap < b.overlap;
        if (!min_overlap && (a.overlap == 0) != (b.overlap == 0))
            return a.overlap == 0;
        int ax = rtl ? -a.x : a.x, bx = rtl ? -b.x : b.x;
        int ay = btt ? -a.y : a.y, by = btt ? -b.y : b.y;
        if (col)
            return ax != bx ? ax < bx : ay < by;
        return ay != by ? ay < by : ax < bx;
    };
    Candidate best = cands[0];
    for (const Candidate &cd : cands)
        if (better(cd, best))
            best = cd;
    std::string why = strategy;
    if (!min_overlap && best.overlap > 0) {
        why += ": no free spot, cascaded";
        // smart placement found no free spot: fall back to cascading
        static int cascade = 0;
        int step = std::max(16, s.theme.window.effectiveTitleHeight() + 2);
        best.x = area.x + (cascade % 8) * step;
        best.y = area.y + (cascade % 8) * step;
        ++cascade;
    }
    w->move(best.x, best.y);
    // a big window (as big as the area) cascaded: still all on the screen,
    // its edges and buttons reachable
    clampInto(w, area);
    return why;
}

void placeWindow(Server &s, Window *w) {
    std::string why = placeBy(s, w);
    FBWL_TRACE(Place, "place: \"%s\" %dx%d at %d,%d: %s", w->title().c_str(), w->frameWidth(), w->frameHeight(), w->x,
               w->y, why.c_str());
}

} // namespace fbwl
