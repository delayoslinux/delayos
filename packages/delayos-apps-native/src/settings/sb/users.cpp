// 하는 일: 이 PC의 사용자 계정 목록을 읽고, 계정 추가·유형(관리자/표준)·이름·다른 사람의 암호·삭제를 맡아요 (sb/users.py 를 옮김).
// 부르는 곳: settings Users.qml 이 "sb.users.<함수>" 로 불러요 (SB_FN 표), sbcli (시험).
//
// Reading needs no privileges: passwd/group, logind's /run/systemd/users/<uid>, AccountsService over busctl.
// Every change is one path only: pkexec /usr/lib/delayos/delay-sys-helper user-add|user-type|user-name|
// user-password|user-delete. Passwords go to the helper on stdin: never an argument, never logged or returned.
#include "users.h"

#include <cerrno>
#include <csignal>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <grp.h>
#include <map>
#include <mutex>
#include <pwd.h>
#include <set>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <algorithm>

extern char **environ;

namespace ds::settings::sb::users {

namespace {

const char *const HELPER = "/usr/lib/delayos/delay-sys-helper";
const char *const AS = "org.freedesktop.Accounts";

// AccountsService notices a changed /etc/shadow a moment later: what this page just set wins for a few seconds
std::mutex g_pw_lock;
std::map<std::string, std::pair<std::string, double>> g_pw;

double monotonic() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

bool live() { return is_dir("/run/archiso"); }

// ---------------------------------------------------------------- small Python-str helpers

std::string_view re_body(std::string_view s) { return (!s.empty() && s.back() == '\n') ? s.substr(0, s.size() - 1) : s; }

// ^[a-z_][a-z0-9_-]{0,max}$ (Python re: `$` also before one trailing "\n")
bool login_re(std::string_view s, size_t max) {
    s = re_body(s);
    if (s.empty() || s.size() > max + 1) return false;
    if (!((s[size_t{0}] >= 'a' && s[size_t{0}] <= 'z') || s[size_t{0}] == '_')) return false;
    for (size_t i = 1; i < s.size(); i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    }
    return true;
}
bool name_re(std::string_view s) { return login_re(s, 30); }    // a new login name (the installer's rule)
bool old_re(std::string_view s) { return login_re(s, 31); }     // an existing one

// code point at s[i] (UTF-8), advancing i
uint32_t next_cp(std::string_view s, size_t &i) {
    unsigned char b = s[i];
    int n = b < 0x80 ? 1 : (b >> 5) == 6 ? 2 : (b >> 4) == 14 ? 3 : (b >> 3) == 30 ? 4 : 1;
    if (i + n > s.size()) n = 1;
    uint32_t c = n == 1 ? b : n == 2 ? (b & 0x1F) : n == 3 ? (b & 0x0F) : (b & 0x07);
    for (int k = 1; k < n; k++) c = (c << 6) | ((unsigned char)s[i + k] & 0x3F);
    i += n;
    return c;
}
bool pyspace(uint32_t c) {     // str.isspace()
    return (c >= 9 && c <= 13) || (c >= 0x1C && c <= 0x20) || c == 0x85 || c == 0xA0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}
std::string pystrip(std::string_view s) {
    size_t a = 0, b = 0;
    bool found = false;
    for (size_t i = 0; i < s.size();) {
        size_t at = i;
        if (!pyspace(next_cp(s, i))) {
            if (!found) a = at;
            found = true;
            b = i;
        }
    }
    return found ? std::string(s.substr(a, b - a)) : std::string();
}

// The helper's rule for a full name: 1..120 bytes, no control characters, none of : , = and no leading "-".
bool real_ok(const std::string &real) {
    if (real.empty() || real != pystrip(real) || real[size_t{0}] == '-') return false;
    if (real.size() > 120) return false;
    for (unsigned char c : real) if (c < 32 || c == 127 || c == ':' || c == ',' || c == '=') return false;
    return true;
}

// 1..512 bytes, no control characters (bytes are enough: a UTF-8 sequence has no byte below 0x80)
bool pw_ok(const std::string &pw) {
    if (pw.empty() || pw.size() > 512) return false;
    for (unsigned char c : pw) if (c < 32 || c == 127) return false;
    return true;
}

// ---------------------------------------------------------------- passwd / group

struct Pw { std::string name, gecos, dir, shell; uid_t uid = 0; gid_t gid = 0; };
std::mutex g_ent_lock;         // getpwent walks one shared list

Pw from(const passwd *p) {
    Pw o;
    o.name = p->pw_name ? p->pw_name : "";
    o.gecos = p->pw_gecos ? p->pw_gecos : "";
    o.dir = p->pw_dir ? p->pw_dir : "";
    o.shell = p->pw_shell ? p->pw_shell : "";
    o.uid = p->pw_uid;
    o.gid = p->pw_gid;
    return o;
}

bool getpw_name(const std::string &name, Pw *out = nullptr) {
    std::vector<char> buf(16384);
    passwd pw, *res = nullptr;
    while (getpwnam_r(name.c_str(), &pw, buf.data(), buf.size(), &res) == ERANGE && buf.size() < (1u << 22)) buf.resize(buf.size() * 2);
    if (!res) return false;
    if (out) *out = from(res);
    return true;
}
bool getpw_uid(uid_t uid, Pw &out) {
    std::vector<char> buf(16384);
    passwd pw, *res = nullptr;
    while (getpwuid_r(uid, &pw, buf.data(), buf.size(), &res) == ERANGE && buf.size() < (1u << 22)) buf.resize(buf.size() * 2);
    if (!res) return false;
    out = from(res);
    return true;
}
bool getgr_name(const std::string &name, int64_t *gid = nullptr, std::set<std::string> *mem = nullptr) {
    std::vector<char> buf(16384);
    group gr, *res = nullptr;
    while (getgrnam_r(name.c_str(), &gr, buf.data(), buf.size(), &res) == ERANGE && buf.size() < (1u << 22)) buf.resize(buf.size() * 2);
    if (!res) return false;
    if (gid) *gid = res->gr_gid;
    if (mem) for (char **m = res->gr_mem; m && *m; m++) mem->insert(*m);
    return true;
}

// Accounts of people: uid 1000..59999 with a login shell (the helper's rule), by uid, each name once.
std::vector<Pw> humans() {
    std::vector<Pw> res;
    std::set<std::string> seen;
    {
        std::lock_guard<std::mutex> g(g_ent_lock);
        setpwent();
        while (passwd *p = getpwent()) {
            if (!(p->pw_uid >= 1000 && p->pw_uid < 60000) || seen.count(p->pw_name ? p->pw_name : "")) continue;
            std::string sh = basename(p->pw_shell ? p->pw_shell : "");
            if (sh == "nologin" || sh == "false" || sh.empty()) continue;
            seen.insert(p->pw_name ? p->pw_name : "");
            res.push_back(from(p));
        }
        endpwent();
    }
    std::stable_sort(res.begin(), res.end(), [](const Pw &a, const Pw &b) { return a.uid < b.uid; });
    return res;
}

struct Wheel { int64_t gid = -1; std::set<std::string> members; };
Wheel wheel() {
    Wheel w;
    if (!getgr_name("wheel", &w.gid, &w.members)) { w.gid = -1; w.members.clear(); }
    return w;
}
bool is_admin(const Pw &p, const Wheel &w) { return w.members.count(p.name) || (int64_t)p.gid == w.gid; }

// logind's view of the user, without a process: "" (not signed in), "active" or "closing"
// (signed out, programs still running). A lingering user manager alone is not a session.
std::string session(uid_t uid) {
    std::string text;
    if (!read_file("/run/systemd/users/" + std::to_string(uid), text)) return "";
    for (auto &line : lines(text)) {
        if (starts(line, "STATE=")) {
            std::string s = strip(std::string_view(line).substr(6));
            if (s == "active" || s == "online" || s == "opening") return "active";
            return s == "closing" ? "closing" : "";
        }
    }
    return "";
}

// (password state, picture file) from AccountsService: "set", "none", "locked" or "unknown".
std::pair<std::string, std::string> acct(uid_t uid) {
    Run r = sh({"busctl", "--system", "call", AS, "/org/freedesktop/Accounts", AS, "FindUserById", "x", std::to_string(uid)}, 5);
    if (r.rc != 0) return {"unknown", ""};
    r = sh({"busctl", "--system", "get-property", AS, "/org/freedesktop/Accounts/User" + std::to_string(uid), std::string(AS) + ".User",
            "PasswordMode", "Locked", "IconFile"}, 5);
    auto ls = lines(r.out);
    if (r.rc != 0 || ls.size() < 3) return {"unknown", ""};
    auto w = split_ws(ls[size_t{0}]);
    std::string mode = w.empty() ? "" : w.back();
    bool locked = ends(strip(ls[1]), "true");
    std::string icon;
    if (starts(ls[2], "s")) {
        std::string t = strip(strip(ls[2]).substr(1));
        size_t a = 0, b = t.size();
        while (a < b && t[a] == '"') a++;
        while (b > a && t[b - 1] == '"') b--;
        icon = t.substr(a, b - a);
    }
    std::string pw = mode == "2" ? "none" : locked ? "locked" : (mode == "0" || mode == "1") ? "set" : "unknown";
    return {pw, icon};
}

std::string pjoin(const std::string &dir, const char *name) {
    if (dir.empty()) return name;
    return ends(dir, "/") ? dir + name : dir + "/" + name;
}

// A picture this user can read: AccountsService's copy first (another user's ~/.face is not readable).
std::pair<std::string, int64_t> avatar(const Pw &p, const std::string &icon) {
    std::vector<std::string> cands{"/var/lib/AccountsService/icons/" + p.name, icon};
    if (p.uid == getuid()) cands.insert(cands.begin(), {pjoin(p.dir, ".face.icon"), pjoin(p.dir, ".face")});
    for (auto &c : cands) {
        if (c.empty() || c[size_t{0}] != '/' || !is_file(c) || access(c.c_str(), R_OK) != 0) continue;
        struct stat st;
        if (stat(c.c_str(), &st) != 0) continue;
        int64_t ns = (int64_t)st.st_mtim.tv_sec * 1000000000LL + st.st_mtim.tv_nsec;
        int64_t ms = ns / 1000000 - ((ns % 1000000) < 0 ? 1 : 0);    // floor, as //
        return {c, ms};
    }
    return {"", 0};
}

std::string first_gecos(const Pw &p) {
    std::string n = p.gecos.substr(0, p.gecos.find(','));
    return n.empty() ? p.name : n;
}

bool is_link(const std::string &path) {
    struct stat st;
    return lstat(path.c_str(), &st) == 0 && S_ISLNK(st.st_mode);
}

// ---------------------------------------------------------------- the helper

// pkexec delay-sys-helper <args>; `secret` (a password) is written to its stdin as one line. Returns the exit
// code as Python's subprocess.run: -signal when killed, 1 when it could not start or ran past 600 s.
int spawn_helper(const std::vector<std::string> &args, const std::string *secret) {
    std::vector<std::string> argv{"pkexec", HELPER};
    argv.insert(argv.end(), args.begin(), args.end());
    std::vector<char *> av;
    for (auto &a : argv) av.push_back(const_cast<char *>(a.c_str()));
    av.push_back(nullptr);

    int in[2] = {-1, -1};
    if (secret && pipe2(in, O_CLOEXEC) != 0) return 1;
    posix_spawn_file_actions_t fa;
    posix_spawnattr_t at;
    posix_spawn_file_actions_init(&fa);
    posix_spawnattr_init(&at);
    if (secret) posix_spawn_file_actions_adddup2(&fa, in[size_t{0}], 0);
    else posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addclosefrom_np(&fa, 3);              // close_fds
    sigset_t def, none;
    sigemptyset(&def);
    sigaddset(&def, SIGPIPE);
    sigaddset(&def, SIGXFSZ);
    sigemptyset(&none);
    posix_spawnattr_setsigdefault(&at, &def);                     // restore_signals
    posix_spawnattr_setsigmask(&at, &none);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSIGMASK);
    pid_t pid = -1;
    int e = posix_spawnp(&pid, "pkexec", &fa, &at, av.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    if (secret) close(in[size_t{0}]);
    if (e != 0) {
        if (secret) close(in[1]);
        return 1;
    }
    if (secret) {
        std::string line;
        line.reserve(secret->size() + 1);                         // one buffer, wiped below
        line.append(*secret);
        line.push_back('\n');
        sigset_t pipe_set, old;
        sigemptyset(&pipe_set);
        sigaddset(&pipe_set, SIGPIPE);
        pthread_sigmask(SIG_BLOCK, &pipe_set, &old);
        bool epipe = false;
        size_t off = 0;
        while (off < line.size()) {
            ssize_t n = write(in[1], line.data() + off, line.size() - off);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) { epipe = errno == EPIPE; break; }
            off += n;
        }
        if (epipe) {                                              // the helper is gone: drop our SIGPIPE
            timespec zero{0, 0};
            sigtimedwait(&pipe_set, nullptr, &zero);
        }
        pthread_sigmask(SIG_SETMASK, &old, nullptr);
        explicit_bzero(line.data(), line.size());
        close(in[1]);
    }
    int status = 0;
    double end = monotonic() + 600;
    for (;;) {
        pid_t r = waitpid(pid, &status, WNOHANG);
        if (r == pid) break;
        if (r < 0 && errno != EINTR) return 1;
        if (monotonic() > end) {
            kill(pid, SIGKILL);
            while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
            return 1;
        }
        timespec ts{0, 50 * 1000 * 1000};
        nanosleep(&ts, nullptr);
    }
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return -WTERMSIG(status);
    return 1;
}

Json run(const std::vector<std::string> &args, const std::string *secret = nullptr) {
    int rc = spawn_helper(args, secret);
    if (rc == 0) return ok(true);
    if (rc == 11) return Json::obj({{"ok", true}, {"warn", "homeleft"}});   // user-delete: home folder left
    // the helper's exit codes (126 / 127 are pkexec's: dismissed or not authorized)
    const char *msg = "fail";
    switch (rc) {
    case 2: msg = "invalid"; break;
    case 3: msg = "unsupported"; break;
    case 4: msg = "busy"; break;
    case 5: msg = "taken"; break;
    case 6: msg = "lastadmin"; break;
    case 7: msg = "self"; break;
    case 8: msg = "password"; break;
    case 9: msg = "home"; break;
    }
    return Json::obj({{"ok", false}, {"msg", msg}, {"cancelled", rc == 126 || rc == 127}});
}

Json no(const char *msg) { return Json::obj({{"ok", false}, {"msg", msg}, {"cancelled", false}}); }

// The listed account with this login name.
bool find(const std::string &login, Pw &out) {
    if (!old_re(login)) return false;
    for (auto &p : humans()) if (p.name == login) { out = p; return true; }
    return false;
}

// True when p is an administrator and the only one.
bool last_admin(const Pw &p) {
    Wheel w = wheel();
    if (!is_admin(p, w)) return false;
    int n = 0;
    for (auto &q : humans()) if (is_admin(q, w)) n++;
    return n <= 1;
}

void pw_set(const std::string &login, const char *v) {
    std::lock_guard<std::mutex> g(g_pw_lock);
    g_pw[login] = {v, monotonic() + 15};
}

} // namespace

Json state() {
    uid_t myuid = getuid();
    std::vector<Pw> people = humans();
    Wheel w = wheel();
    std::vector<std::pair<std::string, std::string>> info(people.size());
    if (!people.empty()) {
        std::vector<std::function<void()>> calls;
        for (size_t i = 0; i < people.size(); i++) calls.push_back([&, i] { info[i] = acct(people[i].uid); });
        parallel(calls);
    }
    double now = monotonic();
    Json me, users = Json::arr();
    int admins = 0;
    for (size_t i = 0; i < people.size(); i++) {
        const Pw &p = people[i];
        std::string pw = info[i].first;
        const std::string &icon = info[i].second;
        {
            std::lock_guard<std::mutex> g(g_pw_lock);
            auto o = g_pw.find(p.name);
            if (o != g_pw.end()) {
                if (o->second.second > now) pw = o->second.first;
                else g_pw.erase(o);
            }
        }
        bool admin = is_admin(p, w);
        admins += admin ? 1 : 0;
        auto [av, rev] = avatar(p, icon);
        Json d = Json::obj();
        d.set("user", p.name).set("uid", Json((int64_t)p.uid)).set("name", first_gecos(p)).set("admin", admin).set("pw", pw);
        d.set("session", session(p.uid)).set("avatar", av).set("avatarRev", Json(rev)).set("home", p.dir);
        // the helper only deletes a home folder that is /home/<name>
        d.set("homeStd", p.dir == "/home/" + p.name && is_dir(p.dir) && !is_link(p.dir));
        if (p.uid == myuid) me = d;
        else users.push(d);
    }
    if (!me.truthy()) {        // the own account is not one of the listed ones (a system shell, uid outside the range)
        Pw u;
        me = Json::obj();
        if (getpw_uid(myuid, u)) {
            me.set("user", u.name).set("uid", Json((int64_t)myuid)).set("name", first_gecos(u)).set("admin", is_admin(u, w));
            me.set("pw", "unknown").set("session", "active").set("avatar", "").set("avatarRev", 0).set("home", u.dir);
            me.set("homeStd", false).set("unlisted", true);
        } else {
            me.set("user", "").set("uid", Json((int64_t)myuid)).set("name", "").set("admin", false).set("unlisted", true);
        }
    }
    return Json::obj({{"me", me}, {"users", users}, {"admins", admins}, {"live", live()}});
}

// A new account. nopass: without a password (password is ignored); else password must not be empty.
Json add_user(const std::string &login, const std::string &real0, bool admin, const std::string &password, bool nopass) {
    if (live()) return no("live");
    if (!name_re(login)) return no("name");
    std::string real = pystrip(real0);
    if (real.empty()) real = login;
    if (!real_ok(real)) return no("realname");
    if (getpw_name(login)) return no("taken");
    if (getgr_name(login)) return no("taken");          // "games", "git", "video" ...: taken by the system
    struct stat st;
    if (lstat(("/home/" + login).c_str(), &st) == 0) return no("home");
    if (!nopass && !pw_ok(password)) return no("password");
    Json r = run({"user-add", login, admin ? "admin" : "standard", nopass ? "nopass" : "password", real}, nopass ? nullptr : &password);
    if (r["ok"].truthy()) pw_set(login, nopass ? "none" : "set");
    return r;
}

// Administrator (wheel) or standard user. The last administrator stays one (also the own account).
Json set_admin(const std::string &login, bool admin) {
    if (live()) return no("live");
    Pw p;
    if (!find(login, p)) return no("invalid");
    if (!admin && last_admin(p)) return no("lastadmin");
    return run({"user-type", login, admin ? "admin" : "standard"});
}

Json set_realname(const std::string &login, const std::string &real0) {
    if (live()) return no("live");
    std::string real = pystrip(real0);
    Pw p;
    if (!find(login, p)) return no("invalid");
    if (!real_ok(real)) return no("realname");
    return run({"user-name", login, real});
}

// A new password for another account (the own one: 로그인 옵션, which asks for the current password).
Json set_password(const std::string &login, const std::string &password) {
    if (live()) return no("live");
    Pw p;
    if (!find(login, p)) return no("invalid");
    if (p.uid == getuid()) return no("self");
    if (!pw_ok(password)) return no("password");
    Json r = run({"user-password", login}, &password);
    if (r["ok"].truthy()) pw_set(login, "set");
    return r;
}

// Delete another account; its home folder is kept unless remove_home. Never the own account, the last
// administrator, or an account that is signed in (the helper also refuses while it has running programs).
Json delete_user(const std::string &login, bool remove_home) {
    if (live()) return no("live");
    Pw p;
    if (!find(login, p)) return no("invalid");
    if (p.uid == getuid()) return no("self");
    if (last_admin(p)) return no("lastadmin");
    if (!session(p.uid).empty()) return no("busy");
    Json r = run({"user-delete", login, remove_home ? "remove" : "keep"});
    if (r["ok"].truthy()) {
        std::lock_guard<std::mutex> g(g_pw_lock);
        g_pw.erase(login);
    }
    return r;
}

// ---------------------------------------------------------------- CLI / bridge table (Python positional args)
// A non-string login/real/password is "" here: every check then answers as Python's isinstance test does.
SB_FN("users.state", [](const Json &) -> Json { return state(); });
SB_FN("users.add_user", [](const Json &a) -> Json { return add_user(a[size_t{0}].s(), a[1].s(), a[2].truthy(), a[3].s(), a[4].truthy()); });
SB_FN("users.set_admin", [](const Json &a) -> Json { return set_admin(a[size_t{0}].s(), a[1].truthy()); });
SB_FN("users.set_realname", [](const Json &a) -> Json { return set_realname(a[size_t{0}].s(), a[1].s()); });
SB_FN("users.set_password", [](const Json &a) -> Json { return set_password(a[size_t{0}].s(), a[1].s()); });
SB_FN("users.delete_user", [](const Json &a) -> Json { return delete_user(a[size_t{0}].s(), a[1].truthy()); });

} // namespace ds::settings::sb::users
