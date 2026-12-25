// 하는 일: launch.h 구현 (posix_spawn, 자식은 새 세션; 좀비는 SIGCHLD 무시로 자동 회수).
#include "core/launch.h"
#include "core/loop.h"
#include <unordered_map>
#include "wl/wl.h"
#include <csignal>
#include <cstring>
#include <cstdlib>
#include <spawn.h>
#include <sys/stat.h>
#include <unistd.h>

extern char **environ;

namespace ds::launch {
static std::string resolve(std::string_view id) {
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
    // reverse-DNS app id whose .desktop file has the short name: Calamares says "io.calamares.calamares" but ships
    // calamares.desktop, so the installer's dock tile had no icon (final ISO live test). Try the last part once.
    std::string base = name.substr(0, name.size() - 8);
    size_t dot = base.rfind('.');
    if (dot != std::string::npos && dot + 1 < base.size()) return resolve(base.substr(dot + 1));
    return {};
}

// Icon, grouping and tooltip lookups for the same window repeat within one frame.
std::string desktop_path(std::string_view id) {
    static std::unordered_map<std::string, std::string> batch;
    static uint64_t until = 0;
    const auto now = Loop::now_us();
    if (now >= until || batch.size() >= 128) { batch.clear(); until = now + 8000; }
    auto [it, first] = batch.try_emplace(std::string(id));
    if (first) it->second = resolve(id);
    return it->second;
}

static bool spawn(const std::vector<std::string> &argv, const std::string &token) {
    if (argv.empty()) return false;
    // AL-01: the activation token goes to the app (KIO passes XDG_ACTIVATION_TOKEN on), none to anything else
    std::vector<char *> env;
    std::string tok = "XDG_ACTIVATION_TOKEN=" + token;
    for (char **e = environ; *e; e++)
        if (strncmp(*e, "XDG_ACTIVATION_TOKEN=", 21) && strncmp(*e, "DESKTOP_STARTUP_ID=", 19)) env.push_back(*e);
    if (!token.empty()) env.push_back(tok.data());
    env.push_back(nullptr);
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
    int r = posix_spawnp(&pid, a[0], nullptr, &at, a.data(), env.data());
    posix_spawnattr_destroy(&at);
    return r == 0;
}

bool run(const std::vector<std::string> &argv) { return spawn(argv, {}); }

bool app(std::string_view id, const std::vector<std::string> &args) {
    std::string p = resolve(id);   // always recheck overrides before actually launching
    if (p.empty()) return false;
    // AL-01: KIO starts it in its own systemd app scope with startup feedback; the token lets KWin focus the
    // window. Without kioclient: gio launch, then delay-shell launch (the old shell's fallback).
    std::string sid(id);
    Wl::get().activation_token([p, args, sid](const std::string &tok) {
        std::vector<std::string> v{"kioclient", "exec", p};
        v.insert(v.end(), args.begin(), args.end());
        if (spawn(v, tok)) return;
        v = {"gio", "launch", p};
        v.insert(v.end(), args.begin(), args.end());
        if (spawn(v, tok)) return;
        spawn({"delay-shell", "launch", sid}, tok);
    });
    return true;
}
}
