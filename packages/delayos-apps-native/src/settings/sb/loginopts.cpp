// 하는 일: 로그인 옵션이에요. 내 암호 바꾸기(passwd 를 가상 터미널에서), 자동 로그인(SDDM), 화면 잠금(kscreenlockerrc)을 읽고 바꿔요.
// 부르는 곳: 설정 앱 LoginOptions.qml 이 "sb.loginopts.<함수>" 로 불러요.
#include "loginopts.h"

#include <cerrno>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <pty.h>
#include <pwd.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

namespace ds::settings::sb::loginopts {

static const char *HELPER = "/usr/lib/delayos/delay-sys-helper";
static const char *NOPASS = "/etc/sddm.conf.d/20-delay-nopass.conf";

static bool my_name(std::string &o) {
    char buf[16384];
    passwd pw, *res = nullptr;
    if (getpwuid_r(getuid(), &pw, buf, sizeof buf, &res) != 0 || !res) return false;
    o = pw.pw_name;
    return true;
}

// [Autologin] User as SDDM sees it (later files win) and the file it came from
static void sddm_autologin(std::string &user, std::string &src) {
    auto files = glob_ext("/usr/lib/sddm/sddm.conf.d", ".conf");
    for (auto &f : glob_ext("/etc/sddm.conf.d", ".conf")) files.push_back(f);
    files.push_back("/etc/sddm.conf");
    user.clear();
    src.clear();
    for (auto &f : files) {
        std::string data;
        if (!read_file(f, data)) continue;
        bool inside = false;
        for (auto &raw : lines(data)) {
            std::string line = strip(raw);
            if (starts(line, "[")) inside = line == "[Autologin]";
            else if (inside && starts(line, "User=")) { user = strip(std::string_view(line).substr(5)); src = f; }
        }
    }
}

// Python int(str): surrounding blanks, a sign, digits with single "_" between them
static bool py_int(std::string_view s0, long long &v) {
    std::string s = strip(s0), d;
    size_t k = 0;
    if (k < s.size() && (s[k] == '+' || s[k] == '-')) d += s[k++];
    if (k >= s.size()) return false;
    for (; k < s.size(); k++) {
        char c = s[k];
        if (c >= '0' && c <= '9') d += c;
        else if (c == '_' && k > 0 && s[k - 1] >= '0' && s[k - 1] <= '9' && k + 1 < s.size() && s[k + 1] >= '0' && s[k + 1] <= '9') continue;
        else return false;
    }
    v = strtoll(d.c_str(), nullptr, 10);
    return true;
}

static bool lockb(const char *key, bool def) {
    return lower(kread("kscreenlockerrc", "Daemon", key, def ? "true" : "false")) != "false";
}
static long long locki(const char *key, long long def) {
    long long v;
    return py_int(kread("kscreenlockerrc", "Daemon", key, std::to_string(def)), v) ? v : def;
}

Json state() {
    std::string me;
    if (!my_name(me)) return err(fmt("KeyError: 'getpwuid(): uid not found: %u'", (unsigned)getuid()));
    std::string user, src;
    sddm_autologin(user, src);
    return Json::obj({
        {"user", me},
        {"live", is_dir("/run/archiso")},
        {"autologin", user == me},
        {"autoOther", !user.empty() && user != me ? user : ""},
        // delay-nopass-login: an account without a password logs in by itself; its file is not ours to remove
        {"autoNoPass", src == NOPASS},
        {"noPass", lower(kread("kscreenlockerrc", "Daemon", "DelayNoPass", "false")) == "true"},
        {"autolock", lockb("Autolock", true)},
        {"timeout", locki("Timeout", 5)},
        {"grace", locki("LockGrace", 5)},
        {"resume", lockb("LockOnResume", true)},
    });
}

Json set_autologin(bool on) {
    int rc = sh({"pkexec", HELPER, "autologin", on ? "on" : "off"}, 600).rc;
    return Json::obj({{"ok", rc == 0}, {"cancelled", rc == 126 || rc == 127}});
}

Json set_lock(const std::string &key, const Json &value) {
    const char *name = nullptr;
    bool boolean = false;
    if (key == "autolock") { name = "Autolock"; boolean = true; }
    else if (key == "resume") { name = "LockOnResume"; boolean = true; }
    else if (key == "timeout") name = "Timeout";
    else if (key == "grace") name = "LockGrace";
    if (!name) return Json::obj({{"ok", false}});
    std::string v;
    if (boolean) {
        v = value.truthy() ? "true" : "false";
    } else {
        long long n = 0;   // Python int(value)
        switch (value.type()) {
        case Json::Int: case Json::Bool: n = value.i(); break;
        case Json::Num:
            if (!std::isfinite(value.d())) return Json::obj({{"ok", false}});
            n = (long long)std::trunc(value.d());
            break;
        case Json::Str:
            if (!py_int(value.s(), n)) return Json::obj({{"ok", false}});
            break;
        default: return Json::obj({{"ok", false}});
        }
        bool timeout = key == "timeout";
        if (n < 0 || n > (timeout ? 1440 : 3600) || (timeout && n < 1)) return Json::obj({{"ok", false}});
        v = std::to_string(n);
    }
    if (sh({"kwriteconfig6", "--notify", "--file", "kscreenlockerrc", "--group", "Daemon", "--key", name, v}, 10).rc != 0)
        return Json::obj({{"ok", false}});
    // the lock daemon reads its settings again, as the KDE page does after saving
    sh({"busctl", "--user", "call", "org.freedesktop.ScreenSaver", "/ScreenSaver", "org.kde.screensaver", "configure"}, 5);
    return Json::obj({{"ok", true}});
}

// passwd/PAM's answer (LC_ALL=C) -> a reason key; never the raw text (the pty may hold echoed input).
// Refused before the new password was asked: the current one was wrong. After it, passwd's own "passwd:" lines say nothing.
static std::string bad(const std::string &text, int news) {
    std::string low = lower(text);
    if (news == 0) return contains(low, "must wait") ? "wait" : "wrong";
    std::vector<std::string> keep;
    for (auto &l : lines(low))
        if (!starts(strip(l), "passwd:")) keep.push_back(l);
    std::string t = join(keep, "\n");
    for (auto &l : keep) explicit_bzero(l.data(), l.size());
    auto any = [&](std::initializer_list<const char *> w) {
        for (auto *x : w) if (contains(t, x)) return true;
        return false;
    };
    std::string r = any({"must wait"}) ? "wait"
                    : any({"too short", "longer password", "shorter than"}) ? "short"
                    : any({"unchanged", "similar", "same as the old", "case changes", "rotated"}) ? "same"
                    : any({"bad password", "too simple", "palindrome", "dictionary", "simplistic"}) ? "weak"
                                                                                                    : "fail";
    explicit_bzero(t.data(), t.size());
    explicit_bzero(low.data(), low.size());
    return r;
}

static size_t u8len(const std::string &s) {
    size_t n = 0;
    for (unsigned char c : s) if ((c & 0xC0) != 0x80) n++;
    return n;
}
static bool write_all(int fd, const std::string &s) {
    size_t off = 0;
    while (off < s.size()) {
        ssize_t n = write(fd, s.data() + off, s.size() - off);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        off += n;
    }
    return true;
}
// a line to type on the terminal, wiped after use
static void type_line(int fd, const std::string &secret) {
    std::string line = secret + "\n";
    write_all(fd, line);
    explicit_bzero(line.data(), line.size());
}

static void wallet_follow() {
    // kwallet-pam opens the wallet with the login password: KWallet asks for its new one (its own dialog, not waited for)
    if (!exists(expand_user("~/.local/share/kwalletd/kdewallet.kwl"))) return;
    detach({"busctl", "--user", "call", "--timeout=600", "org.kde.kwalletd6", "/modules/kwalletd6", "org.kde.KWallet",
            "changePassword", "sxs", "kdewallet", "0", "delay-settings"});
}

Json change_password(const std::string &cur, const std::string &nw) {
    auto bad_char = [](const std::string &s) { return s.find_first_of(std::string("\r\n\0", 3)) != std::string::npos; };
    if (nw.empty() || u8len(nw) > 512 || u8len(cur) > 512 || bad_char(cur) || bad_char(nw))
        return Json::obj({{"ok", false}, {"msg", "invalid"}});
    if (!have("passwd")) return Json::obj({{"ok", false}, {"msg", "fail"}});   // Popen's OSError
    // everything the child needs is made before the fork
    std::vector<std::string> ev;
    for (char **p = environ; p && *p; p++)
        if (!starts(*p, "LC_ALL=") && !starts(*p, "LANG=") && !starts(*p, "LANGUAGE=")) ev.emplace_back(*p);
    ev.push_back("LC_ALL=C");
    ev.push_back("LANG=C");
    ev.push_back("LANGUAGE=");
    std::vector<char *> envp;
    for (auto &s : ev) envp.push_back(s.data());
    envp.push_back(nullptr);
    char arg0[] = "passwd";
    char *argv[] = {arg0, nullptr};
    long maxfd = sysconf(_SC_OPEN_MAX);
    if (maxfd <= 0 || maxfd > 65536) maxfd = 1024;

    int master = -1;
    pid_t pid = forkpty(&master, nullptr, nullptr, nullptr);
    if (pid < 0) return Json::obj({{"ok", false}, {"msg", "fail"}});
    if (pid == 0) {
        signal(SIGPIPE, SIG_DFL);
        for (int fd = 3; fd < maxfd; fd++) close(fd);
        execvpe(argv[0], argv, envp.data());
        _exit(127);
    }
    fcntl(master, F_SETFD, FD_CLOEXEC);

    bool exited = false;
    int status = 0;
    auto poll_child = [&] {
        if (!exited) {
            int st;
            if (waitpid(pid, &st, WNOHANG) == pid) { exited = true; status = st; }
        }
        return exited;
    };
    using clk = std::chrono::steady_clock;
    std::string buf;
    size_t pos = 0;
    int news = 0, curs = 0;
    bool retry = false;
    auto end = clk::now() + std::chrono::seconds(30);
    char chunk[4096];
    while (clk::now() < end) {
        pollfd pf{master, POLLIN, 0};
        int pr = poll(&pf, 1, 200);
        if (pr < 0 && errno == EINTR) continue;
        if (pr > 0) {
            ssize_t n = read(master, chunk, sizeof chunk);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) {   // EIO: passwd ended and closed the terminal
                if (poll_child()) break;
                usleep(50000);
                continue;
            }
            buf.append(chunk, n);
            std::string tail = buf.substr(pos);
            while (!tail.empty() && isspace((unsigned char)tail.back())) tail.pop_back();
            if (!ends(tail, ":")) continue;
            auto ls = lines(tail);
            std::string last = ls.empty() ? "" : lower(ls.back());
            pos = buf.size();
            if (!contains(last, "password")) continue;
            if (contains(last, "new") || contains(last, "retype")) {
                if (news >= 2) { retry = true; break; }   // asked again: the new one was refused (PAM retry)
                news++;
                type_line(master, nw);
            } else {                                      // "Current password:"
                if (curs >= 1) break;                     // asked again: never loop on a wrong one
                curs++;
                type_line(master, cur);
            }
        } else if (pr == 0 && poll_child()) {
            break;
        }
    }
    explicit_bzero(chunk, sizeof chunk);
    if (!poll_child()) kill(pid, SIGKILL);
    for (int k = 0; k < 500 && !poll_child(); k++) usleep(10000);   // wait(5)
    close(master);
    bool rc0 = exited && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    if (rc0 && !retry) {
        explicit_bzero(buf.data(), buf.size());
        // the account has a password now: the page and the lock screen ask for it
        if (lower(kread("kscreenlockerrc", "Daemon", "DelayNoPass", "false")) == "true")
            sh({"kwriteconfig6", "--file", "kscreenlockerrc", "--group", "Daemon", "--key", "DelayNoPass", "--notify", "false"}, 10);
        wallet_follow();
        return Json::obj({{"ok", true}});
    }
    std::string msg = bad(buf, news);
    explicit_bzero(buf.data(), buf.size());
    if (retry && msg == "fail") msg = "weak";
    return Json::obj({{"ok", false}, {"msg", msg}});
}

// ---- CLI table
static Json missing(const char *f) { return err(std::string("TypeError: ") + f + "() missing a required argument"); }

SB_FN("loginopts.state", [](const Json &) -> Json { return state(); });
SB_FN("loginopts.set_autologin", [](const Json &a) -> Json {
    if (a.size() < 1) return missing("set_autologin");
    return set_autologin(a[size_t{0}].truthy());
});
SB_FN("loginopts.set_lock", [](const Json &a) -> Json {
    if (a.size() < 2) return missing("set_lock");
    return set_lock(a[size_t{0}].is_str() ? a[size_t{0}].s() : "", a[1]);
});
SB_FN("loginopts.change_password", [](const Json &a) -> Json {
    if (a.size() < 2) return missing("change_password");
    if (!a[1].is_str()) return Json::obj({{"ok", false}, {"msg", "invalid"}});
    return change_password(a[size_t{0}].is_str() ? a[size_t{0}].s() : "", a[1].s());
});

} // namespace ds::settings::sb::loginopts
