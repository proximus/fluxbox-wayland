// Process.cc - runs a program and reads its output in the event loop.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Process.hh"

#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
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
        if (j.id)
            kill(j.pid, SIGTERM); // a watched program would run on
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
    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return nullptr;
    }
    if (pid == 0) {
        sigset_t set;
        sigemptyset(&set);
        sigprocmask(SIG_SETMASK, &set, nullptr);
        for (int sig : {SIGPIPE, SIGINT, SIGTERM, SIGHUP, SIGUSR1, SIGUSR2, SIGCHLD})
            signal(sig, SIG_DFL);
        int null = open("/dev/null", O_RDWR);
        dup2(null, 0);
        dup2(pipefd[1], 1);
        dup2(null, 2);
        std::vector<char *> args;
        for (const std::string &a : argv)
            args.push_back(const_cast<char *>(a.c_str()));
        args.push_back(nullptr);
        execvp(args[0], args.data());
        _exit(127);
    }
    close(pipefd[1]);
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
        done(-1, {});
        return;
    }
    j->done = std::move(done);
}

unsigned ProcessRunner::watch(const std::vector<std::string> &argv, Line line, Done exited) {
    Job *j = start(argv);
    if (!j) {
        exited(-1, {});
        return 0;
    }
    j->line = std::move(line);
    j->done = std::move(exited);
    j->id = m_nextId++;
    return j->id;
}

void ProcessRunner::stop(unsigned id) {
    for (Job &j : m_jobs)
        if (id && j.id == id) {
            kill(j.pid, SIGTERM); // its output ends: reaped and called back as usual
            j.line = nullptr;
            j.done = [](int, const std::string &) {};
        }
}

int ProcessRunner::onReadable(int fd, uint32_t mask, void *data) {
    auto *j = static_cast<Job *>(data);
    char buf[4096];
    for (;;) {
        ssize_t n = read(fd, buf, sizeof buf);
        if (n > 0) {
            if (j->out.size() < kMaxOutput)
                j->out.append(buf, static_cast<size_t>(std::min<size_t>(n, kMaxOutput - j->out.size())));
            if (j->line) {
                size_t nl;
                while ((nl = j->out.find('\n')) != std::string::npos) {
                    std::string l = j->out.substr(0, nl);
                    j->out.erase(0, nl + 1);
                    Line cb = j->line; // a copy: stop() in it resets j->line
                    cb(l);
                    if (!j->line)
                        break;
                }
            }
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

} // namespace fbwl
