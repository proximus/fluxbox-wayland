// Process.hh - runs a program (no shell) and calls back with its exit
// status and what it wrote to stdout, without blocking the compositor:
// its output is read in the event loop, and only it is reaped (by its
// pid). For the volume and brightness programs (wpctl, pactl, ddcutil).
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

    void run(const std::vector<std::string> &argv, Done done);
    // A program that keeps running (pactl subscribe): each line of its
    // output as it comes, then its exit (status). Ended (SIGTERM) by stop()
    // and when the runner goes. Returns an id for stop(), 0 when it could
    // not be started (exited called at once).
    using Line = std::function<void(const std::string &line)>;
    unsigned watch(const std::vector<std::string> &argv, Line line, Done exited);
    void stop(unsigned id);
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
        Line line;      // watched: its lines as they come
        unsigned id = 0;
    };
    Job *start(const std::vector<std::string> &argv);
    unsigned m_nextId = 1;
    static int onReadable(int fd, uint32_t mask, void *data);
    static int onTimer(void *data);
    void outputEnded(Job *j);
    bool reap(Job *j); // true: done (called back, removed)
    void finish(Job *j, int status);

    wl_event_loop *m_loop;
    std::list<Job> m_jobs;
};

} // namespace fbwl
