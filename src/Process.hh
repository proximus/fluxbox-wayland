// Process.hh - runs a program (no shell) and calls back with its exit
// status and what it wrote to stdout, without blocking the compositor:
// its output is read in the event loop, and only it is reaped (by its
// pid). For the brightness program (ddcutil) and the like. ChildReaper
// reaps children whose exit status does not matter. Both start programs
// with spawnProgram (posix_spawn, Spawn.hh).
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <cstdint>
#include <functional>
#include <list>
#include <string>
#include <sys/types.h>
#include <vector>

struct wl_event_loop;
struct wl_event_source;

namespace fbwl {

class ProcessRunner {
public:
    // status: the exit status (0 ok), -1 when it could not be started
    using Done = std::function<void(int status, const std::string &out)>;

    explicit ProcessRunner(wl_event_loop *loop) : m_loop(loop) {}
    ~ProcessRunner();
    ProcessRunner(const ProcessRunner &) = delete;
    ProcessRunner &operator=(const ProcessRunner &) = delete;

    // done is called from the event loop, also when it could not be
    // started (-1)
    void run(const std::vector<std::string> &argv, Done done);
    size_t running() const { return m_jobs.size(); }

private:
    struct Job {
        ProcessRunner *runner;
        pid_t pid = -1;
        int fd = -1;
        wl_event_source *source = nullptr, *timer = nullptr;
        std::string out;
        Done done;
        int waited = 0; // reap attempts after the output ended
    };
    Job *start(const std::vector<std::string> &argv);
    static int onReadable(int fd, uint32_t mask, void *data);
    static int onTimer(void *data);
    void outputEnded(Job *j);
    bool reap(Job *j); // true: done (called back, removed)
    void finish(Job *j, int status);

    wl_event_loop *m_loop;
    std::list<Job> m_jobs;
};

// Reaps children only waited for, in the event loop: each by a pidfd,
// which becomes readable when it has ended (no SIGCHLD handler, which
// would also reap the children of others, wlroots' XWayland).
class ChildReaper {
public:
    explicit ChildReaper(wl_event_loop *loop) : m_loop(loop) {}
    ~ChildReaper();
    ChildReaper(const ChildReaper &) = delete;
    ChildReaper &operator=(const ChildReaper &) = delete;

    void reap(pid_t pid);
    size_t waiting() const { return m_children.size(); }

private:
    struct Child {
        ChildReaper *reaper;
        pid_t pid;
        int fd;
        wl_event_source *source;
    };
    static int onEnded(int fd, uint32_t mask, void *data);

    wl_event_loop *m_loop;
    std::list<Child> m_children;
};

} // namespace fbwl
