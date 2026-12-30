// Process.cc - runs a program and reads its output in the event loop.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Process.hh"
#include "Spawn.hh"
#include "wlr.hh"

#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wayland-server-core.h>

namespace fbwl {

namespace {
constexpr size_t kMaxOutput = 64 * 1024;
constexpr int kReapEveryMs = 10;
constexpr int kReapTries = 300; // 3 s after its output ended, then killed
} // namespace

ProcessRunner::~ProcessRunner() {
    for (Job &j : m_jobs) {
        if (j.source)
            wl_event_source_remove(j.source);
        if (j.timer)
            wl_event_source_remove(j.timer);
        if (j.fd >= 0)
            close(j.fd);
        // not waited for: init reaps it once we are gone
    }
}

ProcessRunner::Job *ProcessRunner::start(const std::vector<std::string> &argv) {
    int pipefd[2];
    if (argv.empty() || pipe2(pipefd, O_CLOEXEC) < 0)
        return nullptr;
    SpawnOptions o;
    o.in = kSpawnDevNull;
    o.out = pipefd[1];
    o.err = kSpawnDevNull;
    pid_t pid = spawnProgram(argv, o);
    close(pipefd[1]);
    if (pid < 0) {
        close(pipefd[0]);
        return nullptr;
    }
    fcntl(pipefd[0], F_SETFL, fcntl(pipefd[0], F_GETFL) | O_NONBLOCK);
    m_jobs.push_back({});
    Job &j = m_jobs.back();
    j.runner = this;
    j.pid = pid;
    j.fd = pipefd[0];
    j.source = wl_event_loop_add_fd(m_loop, j.fd, WL_EVENT_READABLE | WL_EVENT_HANGUP, onReadable, &j);
    return &j;
}

void ProcessRunner::run(const std::vector<std::string> &argv, Done done) {
    Job *j = start(argv);
    if (!j) {
        // not found or not executable: said from the event loop, as an
        // exit status would be (the caller may start the next one then)
        struct Failed {
            Done done;
        };
        auto *f = new Failed{std::move(done)};
        wl_event_loop_add_idle(m_loop, [](void *d) {
            auto *f = static_cast<Failed *>(d);
            Done cb = std::move(f->done);
            delete f;
            cb(-1, {});
        }, f);
        return;
    }
    j->done = std::move(done);
}

int ProcessRunner::onReadable(int fd, uint32_t mask, void *data) {
    auto *j = static_cast<Job *>(data);
    char buf[4096];
    for (;;) {
        ssize_t n = read(fd, buf, sizeof buf);
        if (n > 0) {
            if (j->out.size() < kMaxOutput)
                j->out.append(buf, static_cast<size_t>(std::min<size_t>(n, kMaxOutput - j->out.size())));
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EINTR))
            return 0;
        break; // end of its output (or an error)
    }
    j->runner->outputEnded(j);
    return 0;
}

void ProcessRunner::outputEnded(Job *j) {
    wl_event_source_remove(j->source);
    j->source = nullptr;
    close(j->fd);
    j->fd = -1;
    if (reap(j))
        return;
    // it closed stdout but has not exited yet: look again shortly
    j->timer = wl_event_loop_add_timer(m_loop, onTimer, j);
    wl_event_source_timer_update(j->timer, kReapEveryMs);
}

int ProcessRunner::onTimer(void *data) {
    auto *j = static_cast<Job *>(data);
    ProcessRunner *r = j->runner;
    if (r->reap(j))
        return 0;
    if (++j->waited >= kReapTries)
        kill(j->pid, SIGKILL); // reaped at the next look
    wl_event_source_timer_update(j->timer, kReapEveryMs);
    return 0;
}

bool ProcessRunner::reap(Job *j) {
    int status = 0;
    pid_t r = waitpid(j->pid, &status, WNOHANG);
    if (r == 0)
        return false;
    finish(j, r == j->pid && WIFEXITED(status) ? WEXITSTATUS(status) : -1);
    return true;
}

void ProcessRunner::finish(Job *j, int status) {
    if (j->timer)
        wl_event_source_remove(j->timer);
    Done done = std::move(j->done);
    std::string out = std::move(j->out);
    for (auto it = m_jobs.begin(); it != m_jobs.end(); ++it)
        if (&*it == j) {
            m_jobs.erase(it);
            break;
        }
    done(status, out); // may run the next program
}

ChildReaper::~ChildReaper() {
    for (Child &c : m_children) {
        if (c.source)
            wl_event_source_remove(c.source);
        if (c.fd >= 0)
            close(c.fd);
        // not waited for: init reaps it once we are gone
    }
}

void ChildReaper::reap(pid_t pid) {
    if (pid <= 0)
        return;
    int fd = static_cast<int>(syscall(SYS_pidfd_open, pid, 0));
    if (fd < 0) {
        // a kernel without pidfds (before 5.3): it is a child that ends at
        // once (setsid --fork), wait for it here
        wlr_log_errno(WLR_ERROR, "pidfd_open %d", pid);
        waitpid(pid, nullptr, 0);
        return;
    }
    m_children.push_back({this, pid, fd, nullptr});
    Child &c = m_children.back();
    c.source = wl_event_loop_add_fd(m_loop, fd, WL_EVENT_READABLE, onEnded, &c);
}

int ChildReaper::onEnded(int, uint32_t, void *data) {
    auto *c = static_cast<Child *>(data);
    ChildReaper *r = c->reaper;
    waitpid(c->pid, nullptr, WNOHANG);
    wl_event_source_remove(c->source);
    close(c->fd);
    for (auto it = r->m_children.begin(); it != r->m_children.end(); ++it)
        if (&*it == c) {
            r->m_children.erase(it);
            break;
        }
    return 0;
}

} // namespace fbwl
