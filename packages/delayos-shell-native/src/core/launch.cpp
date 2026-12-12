// 하는 일: launch.h 구현 (posix_spawn, 자식은 새 세션; 좀비는 SIGCHLD 무시로 자동 회수).
#include "core/launch.h"
#include <csignal>
#include <cstdlib>
#include <spawn.h>
#include <sys/stat.h>
#include <unistd.h>

extern char **environ;

namespace ds::launch {
std::string desktop_path(std::string_view id) {
    std::string name(id);
    if (name.size() < 8 || name.compare(name.size() - 8, 8, ".desktop")) name += ".desktop";
    std::vector<std::string> dirs;
    const char *home = getenv("HOME");
    const char *xdh = getenv("XDG_DATA_HOME");
    if (xdh && *xdh) dirs.push_back(xdh); else if (home) dirs.push_back(std::string(home) + "/.local/share");
    const char *xdd = getenv("XDG_DATA_DIRS");
    std::string dd = xdd && *xdd ? xdd : "/usr/local/share:/usr/share";
    for (size_t a = 0; a <= dd.size();) {
        size_t b = dd.find(':', a);
        if (b == std::string::npos) b = dd.size();
        if (b > a) dirs.push_back(dd.substr(a, b - a));
        a = b + 1;
    }
    struct stat st;
    for (auto &d : dirs) {
        std::string p = d + "/applications/" + name;
        if (stat(p.c_str(), &st) == 0) return p;
    }
    return {};
}

bool run(const std::vector<std::string> &argv) {
    if (argv.empty()) return false;
    std::vector<char *> a;
    for (auto &s : argv) a.push_back(const_cast<char *>(s.c_str()));
    a.push_back(nullptr);
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSID | POSIX_SPAWN_SETSIGMASK);
    sigset_t none;
    sigemptyset(&none);
    posix_spawnattr_setsigmask(&at, &none);
    pid_t pid;
    int r = posix_spawnp(&pid, a[0], nullptr, &at, a.data(), environ);
    posix_spawnattr_destroy(&at);
    return r == 0;
}

bool app(std::string_view id, const std::vector<std::string> &args) {
    std::string p = desktop_path(id);
    if (p.empty()) return false;
    std::vector<std::string> v{"kioclient", "exec", p};
    v.insert(v.end(), args.begin(), args.end());
    return run(v);
}
}
