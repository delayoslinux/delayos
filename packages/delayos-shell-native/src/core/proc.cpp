// 하는 일: proc.h 구현.
#include "core/proc.h"
#include "core/launch.h"
#include "core/loop.h"
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <map>
#include <spawn.h>
#include <sys/epoll.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

namespace ds::proc {
namespace {
struct Child {
    pid_t pid = -1;
    int pidfd = -1, out = -1, err = -1, in = -1;
    int w_pid = -1, w_out = -1, w_err = -1, w_in = -1;
    std::string obuf, ebuf, ibuf;
    size_t ioff = 0;
    Options o;
    bool exited = false;
    int code = 0;
};
std::map<pid_t, Child *> &g_children = *new std::map<pid_t, Child *>;   // never destroyed (exit order)

void close_w(int &w, int &fd) {
    if (w >= 0) { Loop::get().unwatch(w); w = -1; }
    if (fd >= 0) { close(fd); fd = -1; }
}
void flush_lines(std::string &buf, const std::function<void(const std::string &)> &cb, bool all) {
    size_t s = 0, nl;
    while ((nl = buf.find_first_of("\n\r", s)) != std::string::npos) {   // \r: progress bars redraw one line
        if (nl > s && cb) cb(buf.substr(s, nl - s));
        s = nl + 1;
    }
    buf.erase(0, s);
    if (all && !buf.empty()) { if (cb) cb(buf); buf.clear(); }
}
void maybe_done(Child *c) {
    // the exit is reported after the last output line
    if (!c->exited || c->out >= 0 || c->err >= 0) return;
    g_children.erase(c->pid);
    close_w(c->w_in, c->in);
    auto f = std::move(c->o.on_exit);
    int code = c->code;
    delete c;
    if (f) f(code);
}
void reader(Child *c, bool err) {
    int &fd = err ? c->err : c->out;
    int &w = err ? c->w_err : c->w_out;
    std::string &buf = err ? c->ebuf : c->obuf;
    auto &cb = err ? c->o.on_err : c->o.on_line;
    char tmp[8192];
    for (;;) {
        ssize_t n = read(fd, tmp, sizeof tmp);
        if (n > 0) { buf.append(tmp, size_t(n)); continue; }
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) { flush_lines(buf, cb, false); return; }
        flush_lines(buf, cb, true);   // EOF
        close_w(w, fd);
        maybe_done(c);
        return;
    }
}
int pipe_nb(int p[2]) { return pipe2(p, O_CLOEXEC); }
} // namespace

pid_t spawn(const std::vector<std::string> &argv, Options o) {
    if (argv.empty()) { auto f = std::move(o.on_exit); if (f) Loop::get().defer([f] { f(-1); }); return -1; }
    int po[2] = {-1, -1}, pe[2] = {-1, -1}, pi[2] = {-1, -1};
    bool want_err = !o.merge_stderr;
    bool want_in = !o.stdin_data.empty();
    if (pipe_nb(po) < 0 || (want_err && pipe_nb(pe) < 0) || (want_in && pipe_nb(pi) < 0)) {
        for (int fd : {po[0], po[1], pe[0], pe[1], pi[0], pi[1]}) if (fd >= 0) close(fd);
        auto f = std::move(o.on_exit); if (f) Loop::get().defer([f] { f(-1); });
        return -1;
    }
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, po[1], 1);
    posix_spawn_file_actions_adddup2(&fa, want_err ? pe[1] : po[1], 2);
    if (want_in) posix_spawn_file_actions_adddup2(&fa, pi[0], 0);
    else posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    if (!o.cwd.empty()) posix_spawn_file_actions_addchdir_np(&fa, o.cwd.c_str());
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    sigset_t none;
    sigemptyset(&none);
    posix_spawnattr_setsigmask(&at, &none);           // the app may block signals (signalfd); the child must not
    sigset_t def;
    sigemptyset(&def);
    sigaddset(&def, SIGTERM); sigaddset(&def, SIGINT); sigaddset(&def, SIGPIPE); sigaddset(&def, SIGCHLD);
    posix_spawnattr_setsigdefault(&at, &def);
    posix_spawnattr_setpgroup(&at, 0);                // its own group: kill() reaches its children too
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETPGROUP);
    std::vector<char *> av;
    for (auto &a : argv) av.push_back(const_cast<char *>(a.c_str()));
    av.push_back(nullptr);
    std::vector<std::string> envs;
    for (char **e = environ; *e; e++) envs.emplace_back(*e);
    for (auto &e : o.env) {
        std::string k = e.substr(0, e.find('=') + 1);
        for (auto it = envs.begin(); it != envs.end();) it = it->rfind(k, 0) == 0 ? envs.erase(it) : it + 1;
        envs.push_back(e);
    }
    std::vector<char *> ev;
    for (auto &e : envs) ev.push_back(e.data());
    ev.push_back(nullptr);
    pid_t pid = -1;
    int rc = posix_spawnp(&pid, av[0], &fa, &at, av.data(), ev.data());
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    close(po[1]);
    if (pe[1] >= 0) close(pe[1]);
    if (pi[0] >= 0) close(pi[0]);
    if (rc != 0) {
        for (int fd : {po[0], pe[0], pi[1]}) if (fd >= 0) close(fd);
        auto f = std::move(o.on_exit); if (f) Loop::get().defer([f] { f(-1); });
        return -1;
    }
    auto *c = new Child;
    c->pid = pid;
    c->o = std::move(o);
    c->out = po[0];
    c->err = pe[0];
    fcntl(c->out, F_SETFL, O_NONBLOCK);
    c->w_out = Loop::get().watch(c->out, EPOLLIN, [c](uint32_t) { reader(c, false); });
    if (c->err >= 0) {
        fcntl(c->err, F_SETFL, O_NONBLOCK);
        c->w_err = Loop::get().watch(c->err, EPOLLIN, [c](uint32_t) { reader(c, true); });
    }
    if (pi[1] >= 0) {
        c->in = pi[1];
        c->ibuf = std::move(c->o.stdin_data);
        fcntl(c->in, F_SETFL, O_NONBLOCK);
        c->w_in = Loop::get().watch(c->in, EPOLLOUT, [c](uint32_t) {
            while (c->ioff < c->ibuf.size()) {
                ssize_t n = write(c->in, c->ibuf.data() + c->ioff, c->ibuf.size() - c->ioff);
                if (n > 0) { c->ioff += size_t(n); continue; }
                if (n < 0 && errno == EAGAIN) return;
                break;
            }
            close_w(c->w_in, c->in);
            c->ibuf.clear();
        });
    }
    c->pidfd = int(syscall(SYS_pidfd_open, pid, 0));
    auto reap = [c] {
        int st = 0;
        pid_t r = waitpid(c->pid, &st, WNOHANG);
        if (r == 0 || (r < 0 && errno == EINTR)) return false;
        c->exited = true;
        // r < 0 (ECHILD): the app ignores SIGCHLD and the kernel reaped it; the code is unknown
        if (r != c->pid) c->code = 0;
        else c->code = WIFEXITED(st) ? WEXITSTATUS(st) : WIFSIGNALED(st) ? 128 + WTERMSIG(st) : -1;
        close_w(c->w_pid, c->pidfd);
        maybe_done(c);
        return true;
    };
    if (c->pidfd >= 0) {
        c->w_pid = Loop::get().watch(c->pidfd, EPOLLIN, [reap](uint32_t) { reap(); });
    } else {
        // no pidfd (old kernel): poll every 200 ms
        struct Poll { static void again(std::function<bool()> f) { Loop::get().after(200, [f] { if (!f()) again(f); }); } };
        Poll::again(reap);
    }
    g_children[pid] = c;
    return pid;
}

bool kill(pid_t pid, int sig) {
    if (!g_children.count(pid)) return false;
    return ::kill(-pid, sig) == 0 || ::kill(pid, sig) == 0;
}

bool detach(const std::vector<std::string> &argv) { return launch::run(argv); }
bool open_uri(const std::string &uri) { return launch::run({"xdg-open", uri}); }
} // namespace ds::proc
