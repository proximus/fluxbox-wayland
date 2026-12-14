// main.cc - fluxbox-wayland entry point.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Server.hh"
#include "StringUtil.hh"

#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <unistd.h>

using namespace fbwl;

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
           "  FBWL_ALLOW_REMOTE     allow fluxbox-remote-wayland even without allowRemoteActions\n"
           "  XKB_DEFAULT_LAYOUT    keyboard layout (also _MODEL, _VARIANT, _OPTIONS)\n",
           FBWL_VERSION, argv0);
}

int main(int argc, char **argv) {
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
        } else if (a == "-no-slit" || a == "-sync" || a == "-i" || a == "-info") {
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

    if (!getenv("XDG_RUNTIME_DIR")) {
        fprintf(stderr, "XDG_RUNTIME_DIR is not set\n");
        return 1;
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
        const char *cmd = getenv("FBWL_RESTART_CMD");
        if (rc == 101 && cmd && *cmd) {
            execl("/bin/sh", "sh", "-c", cmd, static_cast<char *>(nullptr));
        }
        execvp(argv[0], argv);
        perror("restart");
        return 1;
    }
    return rc;
}
