// Spawn.cc - starting a program with posix_spawn.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Spawn.hh"

#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <spawn.h>
#include <unistd.h>

extern char **environ;

namespace fbwl {

pid_t spawnProgram(const std::vector<std::string> &argv, const SpawnOptions &o) {
    if (argv.empty()) {
        errno = EINVAL;
        return -1;
    }
    posix_spawn_file_actions_t fa;
    posix_spawnattr_t at;
    posix_spawn_file_actions_init(&fa);
    posix_spawnattr_init(&at);
    auto stream = [&](int from, int to) {
        if (from == kSpawnDevNull)
            posix_spawn_file_actions_addopen(&fa, to, "/dev/null", O_RDWR, 0);
        else if (from >= 0)
            posix_spawn_file_actions_adddup2(&fa, from, to); // without close-on-exec there
    };
    stream(o.in, STDIN_FILENO);
    stream(o.out, STDOUT_FILENO);
    stream(o.err, STDERR_FILENO);
    sigset_t none, all;
    sigemptyset(&none);
    sigfillset(&all);
    posix_spawnattr_setsigmask(&at, &none);
    posix_spawnattr_setsigdefault(&at, &all);
    short flags = POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF;
    if (o.newSession)
        flags |= POSIX_SPAWN_SETSID;
    posix_spawnattr_setflags(&at, flags);
    std::vector<char *> args;
    for (const std::string &a : argv)
        args.push_back(const_cast<char *>(a.c_str()));
    args.push_back(nullptr);
    pid_t pid = -1;
    int rc = posix_spawnp(&pid, args[0], &fa, &at, args.data(), environ);
    posix_spawnattr_destroy(&at);
    posix_spawn_file_actions_destroy(&fa);
    if (rc != 0) {
        errno = rc;
        return -1;
    }
    return pid;
}

} // namespace fbwl
