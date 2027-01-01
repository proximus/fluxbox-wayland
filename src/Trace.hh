// Trace.hh - debugging traces by category: FBWL_TRACE=x11,xdg,grab,sync,
// frame,focus,place (or all) logs what the clients of that kind ask for and
// what they get.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <string>
#include <vector>

namespace fbwl {

enum class TraceCategory : unsigned {
    X11 = 1u << 0,  // X11 windows: their requests and our configures
    Xdg = 1u << 1,  // xdg-shell windows: configures, acks, commits, requests
    Grab = 1u << 2, // interactive moves and resizes
    Sync = 1u << 3, // explicit sync: each commit's acquire point, its buffer's release
    Frame = 1u << 4, // a monitor's late refreshes (adaptive sync held steady) and why
    Focus = 1u << 5, // which window gets the focus, and the clicks that may give it
    Place = 1u << 6, // where a new window is placed, and why
};

struct TraceSpec {
    unsigned mask = 0;
    std::vector<std::string> unknown; // names that are no category
};

// "x11,xdg", "all", "": comma or space separated, any case
TraceSpec parseTraceSpec(const std::string &spec);
// FBWL_TRACE, and FBWL_TRACE_X11 (the older name: set and not "0" is x11
// and grab, what it traced); either may be null
TraceSpec traceSpecFromEnv(const char *trace, const char *traceX11);
// the categories' names, for messages ("x11, xdg, grab, sync, frame, focus")
std::string traceCategoryNames();
// the ones in mask, space separated ("x11 grab")
std::string traceMaskNames(unsigned mask);

void setTraceMask(unsigned mask);
extern unsigned g_traceMask;
inline bool traceOn(TraceCategory c) { return (g_traceMask & static_cast<unsigned>(c)) != 0; }

} // namespace fbwl

// A trace line of category cat (X11, Xdg, Grab, Sync, Frame, Focus), at the info level.
// Needs wlr/util/log.h where it is used (the compositor's sources).
#define FBWL_TRACE(cat, ...)                                                                                           \
    do {                                                                                                               \
        if (::fbwl::traceOn(::fbwl::TraceCategory::cat))                                                               \
            wlr_log(WLR_INFO, __VA_ARGS__);                                                                            \
    } while (0)
