// 하는 일: uikit.h 의 구현: 일꾼 스레드 모음, 명령 실행과 줄 단위 출력, 한 개만 켜기 소켓.
// 부르는 곳: uikit.h 를 쓰는 앱 (libdelayui 의 ds::Loop 위에서 돌아요).
#include "uikit.h"
#include <cerrno>
#include <condition_variable>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fcntl.h>
#include <map>
#include <mutex>
#include <poll.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include "core/loop.h"

extern char **environ;

namespace sk::work {
namespace {
struct Job { std::function<void()> bg, fg; };
// never destroyed: the detached workers still wait on g_cv when main() returns, and a destroyed condition variable
// with waiters blocks the exit for ever (the process stayed after its last window closed or after SIGTERM)
std::mutex &g_mu = *new std::mutex;
std::condition_variable &g_cv = *new std::condition_variable;
std::deque<Job> &g_jobs = *new std::deque<Job>;
std::vector<std::function<void()>> &g_done = *new std::vector<std::function<void()>>;
int g_threads = 0, g_idle = 0, g_efd = -1;

void worker() {
    for (;;) {
        Job j;
        {
            std::unique_lock<std::mutex> lk(g_mu);
            g_idle++;
            g_cv.wait(lk, [] { return !g_jobs.empty(); });
            g_idle--;
            j = std::move(g_jobs.front());
            g_jobs.pop_front();
        }
        if (j.bg) j.bg();
        {
            std::lock_guard<std::mutex> lk(g_mu);
            g_done.push_back(std::move(j.fg));
        }
        uint64_t one = 1;
        if (write(g_efd, &one, 8) < 0) {}
    }
}

void drain(uint32_t) {
    uint64_t n;
    if (read(g_efd, &n, 8) < 0) {}
    std::vector<std::function<void()>> v;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        v.swap(g_done);
    }
    for (auto &f : v) if (f) f();
}
} // namespace

void run(std::function<void()> bg, std::function<void()> fg) {
    if (g_efd < 0) {
        g_efd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
        ds::Loop::get().watch(g_efd, EPOLLIN, drain);
    }
    std::lock_guard<std::mutex> lk(g_mu);
    g_jobs.push_back({std::move(bg), std::move(fg)});
    if (g_idle < int(g_jobs.size()) && g_threads < 8) {
        g_threads++;
        std::thread(worker).detach();
    }
    g_cv.notify_one();
}

// ---------------------------------------------------------------- spawn
namespace {
struct Proc {
    pid_t pid = -1;
    int out = -1, pfd = -1, w_out = -1, w_pid = -1;
    bool eof = false, exited = false;
    int rc = 127;
    std::string buf;
    std::function<void(std::string_view)> line;
    std::function<void(int)> done;
};
std::map<int, Proc> g_procs;
int g_next = 1;

void emit_lines(Proc &p, bool all) {
    size_t s = 0;
    for (size_t i = 0; i < p.buf.size(); i++) {
        char c = p.buf[i];
        if (c == '\n' || c == '\r') {
            std::string_view l(p.buf.data() + s, i - s);
            while (!l.empty() && (l.front() == ' ' || l.front() == '\t')) l.remove_prefix(1);
            while (!l.empty() && (l.back() == ' ' || l.back() == '\t')) l.remove_suffix(1);
            if (!l.empty() && p.line) p.line(l);
            s = i + 1;
        }
    }
    p.buf.erase(0, s);
    if (all && !p.buf.empty()) {
        std::string l = p.buf;
        p.buf.clear();
        if (p.line) p.line(l);
    }
}

void finish_if_done(int id) {
    auto it = g_procs.find(id);
    if (it == g_procs.end() || !it->second.eof || !it->second.exited) return;
    Proc p = std::move(it->second);
    g_procs.erase(it);
    emit_lines(p, true);
    if (p.done) p.done(p.rc);
}
} // namespace

int spawn(const std::vector<std::string> &argv, std::function<void(std::string_view)> line,
          std::function<void(int)> done, const std::vector<std::string> &env) {
    if (argv.empty()) return -1;
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) < 0) return -1;
    std::vector<std::string> envs;
    for (char **e = environ; *e; e++) {
        std::string_view kv(*e);
        bool over = false;
        for (auto &n : env) {
            size_t q = n.find('=');
            if (q != std::string::npos && kv.substr(0, q + 1) == std::string_view(n).substr(0, q + 1)) over = true;
        }
        if (!over) envs.emplace_back(kv);
    }
    for (auto &n : env) envs.push_back(n);
    std::vector<char *> av, ev;
    for (auto &a : argv) av.push_back(const_cast<char *>(a.c_str()));
    av.push_back(nullptr);
    for (auto &e : envs) ev.push_back(const_cast<char *>(e.c_str()));
    ev.push_back(nullptr);
    pid_t pid = fork();
    if (pid < 0) { close(fds[0]); close(fds[1]); return -1; }
    if (pid == 0) {
        setpgid(0, 0);
        int nul = open("/dev/null", O_RDONLY);
        if (nul >= 0) dup2(nul, 0);
        dup2(fds[1], 1);
        dup2(fds[1], 2);
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, nullptr);
        execvpe(av[0], av.data(), ev.data());
        _exit(127);
    }
    close(fds[1]);
    fcntl(fds[0], F_SETFL, O_NONBLOCK);
    int id = g_next++;
    Proc &p = g_procs[id];
    p.pid = pid;
    p.out = fds[0];
    p.line = std::move(line);
    p.done = std::move(done);
    p.pfd = int(syscall(SYS_pidfd_open, pid, 0));
    p.w_out = ds::Loop::get().watch(p.out, EPOLLIN, [id](uint32_t) {
        auto it = g_procs.find(id);
        if (it == g_procs.end()) return;
        Proc &q = it->second;
        char b[8192];
        for (;;) {
            ssize_t n = read(q.out, b, sizeof b);
            if (n > 0) { q.buf.append(b, size_t(n)); continue; }
            if (n < 0 && (errno == EAGAIN || errno == EINTR)) break;
            q.eof = true;   // 0 = every writer closed
            break;
        }
        emit_lines(q, false);
        if (q.eof) {
            ds::Loop::get().unwatch(q.w_out);
            close(q.out);
            q.out = -1;
            if (q.pfd < 0 && !q.exited) {   // no pidfd (old kernel): the output ended, wait for the exit
                int st = 0;
                if (waitpid(q.pid, &st, 0) == q.pid) q.rc = WIFEXITED(st) ? WEXITSTATUS(st) : -WTERMSIG(st);
                q.exited = true;
            }
            finish_if_done(id);
        }
    });
    auto reap = [id](uint32_t) {
        auto it = g_procs.find(id);
        if (it == g_procs.end()) return;
        Proc &q = it->second;
        int st = 0;
        if (waitpid(q.pid, &st, WNOHANG) != q.pid) return;
        q.rc = WIFEXITED(st) ? WEXITSTATUS(st) : -WTERMSIG(st);
        q.exited = true;
        if (q.pfd >= 0) { ds::Loop::get().unwatch(q.w_pid); close(q.pfd); q.pfd = -1; }
        finish_if_done(id);
    };
    if (p.pfd >= 0) p.w_pid = ds::Loop::get().watch(p.pfd, EPOLLIN, reap);   // else: reaped when the output ends
    return id;
}

void cancel(int id) {
    auto it = g_procs.find(id);
    if (it != g_procs.end() && it->second.pid > 0) kill(-it->second.pid, SIGTERM);
}
bool running(int id) { return g_procs.count(id) != 0; }
} // namespace sk::work

// ---------------------------------------------------------------- single instance
namespace sk::instance {
namespace {
const char *kTokenArg = "--delay-activation-token=";
int g_srv = -1, g_w = -1;
std::string g_bound;

std::string path_of(const std::string &app_id) {
    const char *r = getenv("XDG_RUNTIME_DIR");
    return std::string(r && *r ? r : "/tmp") + "/delayos-" + app_id + "-" + std::to_string(getuid()) + ".sock";
}
bool addr(const std::string &p, sockaddr_un &a) {
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    if (p.size() >= sizeof a.sun_path) return false;
    memcpy(a.sun_path, p.data(), p.size());
    return true;
}
} // namespace

bool forward(const std::string &app_id, const std::vector<std::string> &args) {
    sockaddr_un a;
    if (!addr(path_of(app_id), a)) return false;
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (s < 0) return false;
    if (connect(s, reinterpret_cast<sockaddr *>(&a), sizeof a) < 0) { close(s); return false; }
    std::string d;
    for (size_t i = 0; i < args.size(); i++) { if (i) d += '\x1f'; d += args[i]; }
    if (const char *t = getenv("XDG_ACTIVATION_TOKEN"); t && *t) { if (!d.empty() || !args.empty()) d += '\x1f'; d += kTokenArg; d += t; }
    d += '\n';
    if (send(s, d.data(), d.size(), MSG_NOSIGNAL) != ssize_t(d.size())) { close(s); return false; }
    // one byte = taken; the end without it = an instance on its way out; no answer in 1 s = busy, it has them
    pollfd pf{s, POLLIN, 0};
    int r = poll(&pf, 1, 1000);
    bool taken = true;
    if (r > 0) { char c; taken = recv(s, &c, 1, 0) == 1; }
    close(s);
    return taken;
}

bool listen(const std::string &app_id, std::function<void(std::vector<std::string>, std::string)> cb) {
    std::string p = path_of(app_id);
    sockaddr_un a;
    if (!addr(p, a)) return false;
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (s < 0) return false;
    if (bind(s, reinterpret_cast<sockaddr *>(&a), sizeof a) < 0) {
        if (errno != EADDRINUSE) { close(s); return false; }
        unlink(p.c_str());   // forward() found nobody: a stale file
        if (bind(s, reinterpret_cast<sockaddr *>(&a), sizeof a) < 0) { close(s); return false; }
    }
    if (::listen(s, 4) < 0) { close(s); return false; }
    g_srv = s;
    g_bound = p;
    g_w = ds::Loop::get().watch(s, EPOLLIN, [cb](uint32_t) {
        for (;;) {
            int c = accept4(g_srv, nullptr, nullptr, SOCK_CLOEXEC);
            if (c < 0) return;
            std::string d;
            char b[4096];
            while (d.size() < 65536 && (d.empty() || d.back() != '\n')) {
                pollfd pf{c, POLLIN, 0};
                if (poll(&pf, 1, 200) <= 0) break;
                ssize_t n = recv(c, b, sizeof b, 0);
                if (n <= 0) break;
                d.append(b, size_t(n));
            }
            char ack = 6;
            if (send(c, &ack, 1, MSG_NOSIGNAL) < 0) {}
            close(c);
            if (!d.empty() && d.back() == '\n') d.pop_back();
            std::vector<std::string> args;
            std::string token;
            size_t st = 0;
            if (!d.empty()) for (;;) {
                size_t e = d.find('\x1f', st);
                std::string x = d.substr(st, e == std::string::npos ? std::string::npos : e - st);
                if (x.rfind(kTokenArg, 0) == 0) token = x.substr(strlen(kTokenArg));
                else args.push_back(x);
                if (e == std::string::npos) break;
                st = e + 1;
            }
            cb(std::move(args), std::move(token));
        }
    });
    return true;
}

void release() {
    if (g_srv >= 0) { ds::Loop::get().unwatch(g_w); close(g_srv); g_srv = -1; }
    if (!g_bound.empty()) { unlink(g_bound.c_str()); g_bound.clear(); }
}
} // namespace sk::instance
