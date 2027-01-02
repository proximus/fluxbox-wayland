// fluxbox-remote.cc - send a command to a running fluxbox-wayland.
//
// Usage: fluxbox-remote-wayland "Command args"
// Like fluxbox-remote, requires session.screen0.allowRemoteActions: true
// (queries starting with '_' always work, and "result": what the last
// command that has one found, ClientPatternTest).
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

int main(int argc, char **argv) {
    if (argc < 2 || !strcmp(argv[1], "-h") || !strcmp(argv[1], "--help")) {
        fprintf(stderr, "usage: %s <fluxbox command>\n"
                        "queries: _windows _workspace _outputs _menu _ping\n"
                        "result: what the last command found (ClientPatternTest)\n", argv[0]);
        return 2;
    }
    std::string cmd;
    for (int i = 1; i < argc; ++i) {
        if (i > 1)
            cmd += ' ';
        cmd += argv[i];
    }
    std::string path;
    if (const char *p = getenv("FLUXBOX_SOCKET"))
        path = p;
    else {
        const char *rt = getenv("XDG_RUNTIME_DIR");
        const char *wd = getenv("WAYLAND_DISPLAY");
        if (!rt || !wd) {
            fprintf(stderr, "FLUXBOX_SOCKET or XDG_RUNTIME_DIR/WAYLAND_DISPLAY must be set\n");
            return 1;
        }
        path = std::string(rt) + "/fluxbox-wayland." + wd + ".sock";
    }
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (path.size() >= sizeof addr.sun_path)
        return 1;
    strcpy(addr.sun_path, path.c_str());
    if (connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) < 0) {
        perror(path.c_str());
        return 1;
    }
    cmd += '\n';
    if (write(fd, cmd.data(), cmd.size()) < 0)
        return 1;
    shutdown(fd, SHUT_WR);
    std::string reply;
    char buf[4096];
    ssize_t n;
    while ((n = read(fd, buf, sizeof buf)) > 0)
        reply.append(buf, static_cast<size_t>(n));
    close(fd);
    fputs(reply.c_str(), stdout);
    return reply.rfind("error", 0) == 0 ? 1 : 0;
}
