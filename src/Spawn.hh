// Spawn.hh - starting a program without copying the compositor: fork()
// copies its whole memory map (with its graphics memory that takes
// milliseconds of the main loop, a late frame while adaptive sync holds the
// desktop steady); posix_spawn does not, it costs the same however big the
// compositor is.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <string>
#include <sys/types.h>
#include <vector>

namespace fbwl {

// for SpawnOptions' descriptors: /dev/null
constexpr int kSpawnDevNull = -2;

struct SpawnOptions {
    // the program's stdin, stdout and stderr: -1 the compositor's,
    // kSpawnDevNull /dev/null, else that descriptor
    int in = -1, out = -1, err = -1;
    // a session and process group of its own (setsid)
    bool newSession = false;
};

// Starts argv (argv[0] looked up in PATH) with the compositor's environment
// and working directory, an empty signal mask and every signal at its
// default (the compositor blocks the ones it handles and ignores SIGPIPE: a
// program expects neither). Returns its pid, or -1 with errno set when it
// could not be started (not found, not executable).
pid_t spawnProgram(const std::vector<std::string> &argv, const SpawnOptions &o = {});

} // namespace fbwl
