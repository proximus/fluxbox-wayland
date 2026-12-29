// main.cc - fluxbox-wayland entry point.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "DefaultFiles.hh"
#include "Server.hh"
#include "Trace.hh"
#include "StringUtil.hh"

#include <csignal>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <pthread.h>
#include <string>
#include <unistd.h>
#include <vector>

using namespace fbwl;

// The compositor handles these signals in its event loop (signalfd via
// wl_event_loop_add_signal). They must be blocked in *every* thread, so block
// them before any thread exists: libraries such as pango start helper
// threads, and a signal delivered to an unblocked thread would take the
// default action and terminate the compositor (e.g. SIGUSR2 = reconfigure).
static const int kHandledSignals[] = {SIGTERM, SIGINT, SIGHUP, SIGUSR1, SIGUSR2};

static void setHandledSignalsBlocked(bool blocked) {
    sigset_t set;
    sigemptyset(&set);
    for (int sig : kHandledSignals)
        sigaddset(&set, sig);
    pthread_sigmask(blocked ? SIG_BLOCK : SIG_UNBLOCK, &set, nullptr);
}

// The compositor exports variables for the programs it starts (its own
// WAYLAND_DISPLAY, DISPLAY of XWayland, ...). A restart re-executes us, and
// wlroots would take an inherited WAYLAND_DISPLAY/DISPLAY to mean "run
// nested", connect to our own (gone) socket and fail. So the environment we
// were started with is saved and put back before restarting.
struct SavedEnv {
    std::string name;
    bool set;
    std::string value;
};
static const char *kExportedVars[] = {"WAYLAND_DISPLAY", "WAYLAND_SOCKET", "DISPLAY",
                                      "FLUXBOX_SOCKET", "XDG_SESSION_TYPE",
                                      "XDG_CURRENT_DESKTOP", "XDG_SESSION_DESKTOP",
                                      "FBWL_RESTART_CMD"};

static std::vector<SavedEnv> saveEnvironment() {
    std::vector<SavedEnv> saved;
    for (const char *n : kExportedVars) {
        const char *v = getenv(n);
        saved.push_back({n, v != nullptr, v ? v : ""});
    }
    return saved;
}

static void restoreEnvironment(const std::vector<SavedEnv> &saved) {
    for (const SavedEnv &e : saved) {
        if (e.set)
            setenv(e.name.c_str(), e.value.c_str(), 1);
        else
            unsetenv(e.name.c_str());
    }
}

static void usage(const char *argv0) {
    printf("fluxbox-wayland %s - the fluxbox window manager as a wayland compositor\n\n"
           "Usage: %s [options]\n"
           "  -rc <file>          use <file> instead of ~/.fluxbox/init\n"
           "  -s, --startup <cmd> run <cmd> once the compositor is ready\n"
           "  -no-xwayland        do not start XWayland (no X11 applications)\n"
           "  -no-toolbar         start with the toolbar hidden\n"
           "  -log <file>         write log output to <file>\n"
           "  -d, --debug         verbose logging\n"
           "  -v, -version        print version and exit\n"
           "  -h, -help           this help\n\n"
           "Environment:\n"
           "  WLR_BACKENDS          wlroots backends (drm, libinput, wayland, x11, headless)\n"
           "  FBWL_SCALE            output scale for all outputs\n"
           "  FBWL_OUTPUT_MODE      highest (default: preferred resolution at the highest\n"
           "                        refresh rate) or preferred (the monitor's preferred mode)\n"
           "  FBWL_ALLOW_REMOTE     allow fluxbox-remote-wayland even without allowRemoteActions\n"
           "  FBWL_TRACE            debugging traces, comma separated: x11 (X11 windows),\n"
           "                        xdg (Wayland windows), grab (moves, resizes), sync\n"
           "                        (explicit sync), or all. FBWL_TRACE_X11=1: x11,grab\n"
           "  XKB_DEFAULT_LAYOUT    keyboard layout (also _MODEL, _VARIANT, _OPTIONS)\n",
           FBWL_VERSION, argv0);
}

// fluxbox-wayland is no GTK program: libraries the session preloads for
// its programs (LD_PRELOAD: gtk3-nocsd from /usr/lib/environment.d, ...)
// hook into its text drawing too (pango's GObjects; gtk3-nocsd looks
// through every loaded library for each one) and cost the main loop
// milliseconds. It starts itself again without them; the programs it
// starts get them back. FBWL_KEEP_LD_PRELOAD=1 keeps them (a preload meant
// for the compositor, e.g. for debugging).
static void startWithoutPreload(char **argv) {
    if (const char *back = getenv("FBWL_CHILD_LD_PRELOAD")) {
        // started again: back in the environment, for the programs only
        setenv("LD_PRELOAD", back, 1);
        unsetenv("FBWL_CHILD_LD_PRELOAD");
        return;
    }
    const char *pre = getenv("LD_PRELOAD");
    const char *keep = getenv("FBWL_KEEP_LD_PRELOAD");
    if (!pre || !*pre || (keep && *keep == '1'))
        return;
    std::string value = pre;
    setenv("FBWL_CHILD_LD_PRELOAD", value.c_str(), 1);
    unsetenv("LD_PRELOAD");
    execv("/proc/self/exe", argv);
    // could not: as it is, with them
    setenv("LD_PRELOAD", value.c_str(), 1);
    unsetenv("FBWL_CHILD_LD_PRELOAD");
}

int main(int argc, char **argv) {
    startWithoutPreload(argv); // before anything else: the process is replaced
    // first thing, before any library can start a thread
    setHandledSignalsBlocked(true);
    // children (XWayland started by wlroots, our spawned programs) must not
    // inherit the blocked signals, or e.g. SIGTERM would not stop them
    pthread_atfork(nullptr, nullptr, [] { setHandledSignalsBlocked(false); });
    const std::vector<SavedEnv> start_env = saveEnvironment();

    Options opts;
    bool debug = false;
    bool no_toolbar = false;
    std::string logfile;
    for (int i = 0; i < argc; ++i)
        opts.argv.emplace_back(argv[i]);
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&](const char *what) -> std::string {
            if (i + 1 >= argc) {
                fprintf(stderr, "%s requires an argument\n", what);
                exit(2);
            }
            return argv[++i];
        };
        if (a == "-rc" || a == "--rc")
            opts.rcFile = next("-rc");
        else if (a == "-s" || a == "--startup")
            opts.startupCmd = next("-s");
        else if (a == "-no-xwayland" || a == "--no-xwayland")
            opts.noXwayland = true;
        else if (a == "-no-toolbar" || a == "--no-toolbar")
            no_toolbar = true;
        else if (a == "-log" || a == "--log")
            logfile = next("-log");
        else if (a == "-d" || a == "--debug")
            debug = true;
        else if (a == "-v" || a == "-version" || a == "--version") {
            printf("fluxbox-wayland %s\n", FBWL_VERSION);
            return 0;
        } else if (a == "-h" || a == "-help" || a == "--help") {
            usage(argv[0]);
            return 0;
        } else if (a == "-display" || a == "-screen") {
            ++i; // X11 options of fluxbox, meaningless here
        } else if (a == "-no-slit") {
            opts.noSlit = true; // dock apps become ordinary windows
        } else if (a == "-sync" || a == "-i" || a == "-info") {
        } else {
            fprintf(stderr, "unknown option %s\n", a.c_str());
            usage(argv[0]);
            return 2;
        }
    }
    opts.debug = debug;

    if (!logfile.empty()) {
        int fd = open(expandPath(logfile).c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
        if (fd >= 0) {
            dup2(fd, STDERR_FILENO);
            close(fd);
        }
    }
    wlr_log_init(debug ? WLR_DEBUG : WLR_INFO, nullptr);
    {
        TraceSpec t = traceSpecFromEnv(getenv("FBWL_TRACE"), getenv("FBWL_TRACE_X11"));
        for (const std::string &u : t.unknown)
            wlr_log(WLR_ERROR, "FBWL_TRACE: no category '%s' (there are %s, and all)", u.c_str(),
                    traceCategoryNames().c_str());
        setTraceMask(t.mask);
        if (t.mask)
            wlr_log(WLR_INFO, "trace: %s%s%s%s", traceOn(TraceCategory::X11) ? "x11 " : "",
                    traceOn(TraceCategory::Xdg) ? "xdg " : "", traceOn(TraceCategory::Grab) ? "grab " : "",
                    traceOn(TraceCategory::Sync) ? "sync" : "");
    }

    if (!getenv("XDG_RUNTIME_DIR")) {
        fprintf(stderr, "XDG_RUNTIME_DIR is not set\n");
        return 1;
    }

    // a new user (no ~/.fluxbox or files missing in it): fluxbox' way, the
    // default init, keys and menu written there; never over a file that
    // is there. Not with -rc (another configuration).
    if (opts.rcFile.empty()) {
        std::string err;
        std::string dir = homeDir() + "/.fluxbox";
        for (const std::string &f : installDefaultFiles(dir, &err))
            wlr_log(WLR_INFO, "new configuration: wrote %s/%s", dir.c_str(), f.c_str());
        if (!err.empty())
            wlr_log(WLR_ERROR, "could not write the default configuration: %s", err.c_str());
    }

    int rc;
    {
        Server server;
        if (!server.init(opts))
            return 1;
        if (no_toolbar)
            server.config.setScr("toolbar.visible", "false"), server.reconfigure();
        rc = server.run();
    }
    if (rc == 100 || rc == 101) {
        // a restart command must not inherit our blocked signals; a
        // re-executed fluxbox-wayland blocks them again itself
        setHandledSignalsBlocked(false);
        const char *c = getenv("FBWL_RESTART_CMD");
        std::string cmd = c ? c : "";
        // back to the environment we were started with (see SavedEnv)
        restoreEnvironment(start_env);
        if (rc == 101 && !cmd.empty()) {
            execl("/bin/sh", "sh", "-c", cmd.c_str(), static_cast<char *>(nullptr));
        }
        execvp(argv[0], argv);
        perror("restart");
        return 1;
    }
    return rc;
}
