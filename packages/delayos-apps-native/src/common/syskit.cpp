// 하는 일: syskit.h 의 구현이에요 (명령 실행, KDE 설정, JSON, 번역, .desktop, 파일 도우미).
// 부르는 곳: syskit.h 를 쓰는 모든 앱 뒷단.
#include "syskit.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <dirent.h>
#include <fcntl.h>
#include <mutex>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <time.h>
#include <unistd.h>
#include <unordered_map>

extern char **environ;

namespace sk {

// ============================================================ Json
const Json &Json::none() { static const Json n; return n; }

bool Json::truthy() const {
    switch (t_) {
    case Null: return false;
    case Bool: return b_;
    case Int: return i_ != 0;
    case Num: return d_ != 0;
    case Str: return !s_.empty();
    case Arr: return !a_.empty();
    case Obj: return !o_.empty();
    }
    return false;
}
const Json &Json::operator[](std::string_view key) const {
    if (t_ == Obj)
        for (auto &kv : o_) if (kv.first == key) return kv.second;
    return none();
}
bool Json::has(std::string_view key) const {
    if (t_ == Obj) for (auto &kv : o_) if (kv.first == key) return true;
    return false;
}
Json *Json::find(std::string_view key) {
    if (t_ == Obj) for (auto &kv : o_) if (kv.first == key) return &kv.second;
    return nullptr;
}
Json &Json::set(std::string_view key, Json v) {
    if (t_ != Obj) *this = obj();
    if (Json *p = find(key)) *p = std::move(v);
    else o_.emplace_back(std::string(key), std::move(v));
    return *this;
}
void Json::erase(std::string_view key) {
    o_.erase(std::remove_if(o_.begin(), o_.end(), [&](auto &kv) { return kv.first == key; }), o_.end());
}
bool Json::operator==(const Json &o) const {
    if (is_num() && o.is_num()) return d() == o.d();
    if (t_ != o.t_) return false;
    switch (t_) {
    case Null: return true;
    case Bool: return b_ == o.b_;
    case Str: return s_ == o.s_;
    case Arr: return a_ == o.a_;
    case Obj:
        if (o_.size() != o.o_.size()) return false;
        for (auto &kv : o_) if (!o.has(kv.first) || !(o[kv.first] == kv.second)) return false;
        return true;
    default: return false;
    }
}

static void dump_str(std::string &o, const std::string &s) {
    o += '"';
    for (unsigned char c : s) {
        switch (c) {
        case '"': o += "\\\""; break;
        case '\\': o += "\\\\"; break;
        case '\n': o += "\\n"; break;
        case '\r': o += "\\r"; break;
        case '\t': o += "\\t"; break;
        case '\b': o += "\\b"; break;
        case '\f': o += "\\f"; break;
        default:
            if (c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
            else o += (char)c;
        }
    }
    o += '"';
}
static void dump_to(std::string &o, const Json &j) {
    switch (j.type()) {
    case Json::Null: o += "null"; break;
    case Json::Bool: o += j.b() ? "true" : "false"; break;
    case Json::Int: o += std::to_string(j.i()); break;
    case Json::Num: {
        double d = j.d();
        if (!std::isfinite(d)) { o += "null"; break; }
        char b[32];
        snprintf(b, sizeof b, "%.17g", d);
        // shortest form that reads back the same (as Python repr)
        for (int p = 1; p <= 17; p++) {
            char t[32];
            snprintf(t, sizeof t, "%.*g", p, d);
            if (strtod(t, nullptr) == d) { memcpy(b, t, sizeof t); break; }
        }
        o += b;
        if (!strpbrk(b, ".eEn")) o += ".0";
        break;
    }
    case Json::Str: dump_str(o, j.s()); break;
    case Json::Arr: {
        o += '[';
        bool first = true;
        for (auto &x : j.items()) { if (!first) o += ','; first = false; dump_to(o, x); }
        o += ']';
        break;
    }
    case Json::Obj: {
        o += '{';
        bool first = true;
        for (auto &kv : j.fields()) {
            if (!first) o += ',';
            first = false;
            dump_str(o, kv.first);
            o += ':';
            dump_to(o, kv.second);
        }
        o += '}';
        break;
    }
    }
}
std::string Json::dump() const { std::string o; dump_to(o, *this); return o; }

namespace {
struct Parser {
    std::string_view s;
    size_t p = 0;
    bool bad = false;
    int depth = 0;
    void ws() { while (p < s.size() && (s[p] == ' ' || s[p] == '\n' || s[p] == '\r' || s[p] == '\t')) p++; }
    bool lit(std::string_view w) {
        if (s.substr(p, w.size()) == w) { p += w.size(); return true; }
        return false;
    }
    static void utf8(std::string &o, uint32_t c) {
        if (c < 0x80) o += (char)c;
        else if (c < 0x800) { o += (char)(0xC0 | c >> 6); o += (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { o += (char)(0xE0 | c >> 12); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
        else { o += (char)(0xF0 | c >> 18); o += (char)(0x80 | (c >> 12 & 63)); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
    }
    bool hex4(uint32_t &v) {
        if (p + 4 > s.size()) return false;
        v = 0;
        for (int k = 0; k < 4; k++) {
            char c = s[p++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= c - '0';
            else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
            else return false;
        }
        return true;
    }
    bool str(std::string &o) {
        if (p >= s.size() || s[p] != '"') return false;
        p++;
        while (p < s.size()) {
            char c = s[p++];
            if (c == '"') return true;
            if (c != '\\') { o += c; continue; }
            if (p >= s.size()) return false;
            char e = s[p++];
            switch (e) {
            case '"': o += '"'; break;
            case '\\': o += '\\'; break;
            case '/': o += '/'; break;
            case 'b': o += '\b'; break;
            case 'f': o += '\f'; break;
            case 'n': o += '\n'; break;
            case 'r': o += '\r'; break;
            case 't': o += '\t'; break;
            case 'u': {
                uint32_t v;
                if (!hex4(v)) return false;
                if (v >= 0xD800 && v < 0xDC00 && p + 6 <= s.size() && s[p] == '\\' && s[p + 1] == 'u') {
                    p += 2;
                    uint32_t lo;
                    if (!hex4(lo)) return false;
                    v = 0x10000 + ((v - 0xD800) << 10) + (lo - 0xDC00);
                }
                utf8(o, v);
                break;
            }
            default: return false;
            }
        }
        return false;
    }
    Json val() {
        ws();
        if (p >= s.size() || ++depth > 200) { bad = true; return {}; }
        Json r;
        char c = s[p];
        if (c == '{') {
            p++;
            r = Json::obj();
            ws();
            if (p < s.size() && s[p] == '}') { p++; depth--; return r; }
            for (;;) {
                ws();
                std::string k;
                if (!str(k)) { bad = true; return {}; }
                ws();
                if (p >= s.size() || s[p] != ':') { bad = true; return {}; }
                p++;
                Json v = val();
                if (bad) return {};
                r.set(k, std::move(v));
                ws();
                if (p < s.size() && s[p] == ',') { p++; continue; }
                if (p < s.size() && s[p] == '}') { p++; break; }
                bad = true;
                return {};
            }
        } else if (c == '[') {
            p++;
            r = Json::arr();
            ws();
            if (p < s.size() && s[p] == ']') { p++; depth--; return r; }
            for (;;) {
                Json v = val();
                if (bad) return {};
                r.push(std::move(v));
                ws();
                if (p < s.size() && s[p] == ',') { p++; continue; }
                if (p < s.size() && s[p] == ']') { p++; break; }
                bad = true;
                return {};
            }
        } else if (c == '"') {
            std::string o;
            if (!str(o)) { bad = true; return {}; }
            r = Json(std::move(o));
        } else if (lit("true")) r = Json(true);
        else if (lit("false")) r = Json(false);
        else if (lit("null")) r = Json();
        else if (lit("NaN")) r = Json(NAN);
        else {
            size_t st = p;
            bool flt = false;
            if (p < s.size() && (s[p] == '-' || s[p] == '+')) p++;
            while (p < s.size() && ((s[p] >= '0' && s[p] <= '9') || s[p] == '.' || s[p] == 'e' || s[p] == 'E' ||
                                    ((s[p] == '-' || s[p] == '+') && (s[p - 1] == 'e' || s[p - 1] == 'E')))) {
                if (s[p] == '.' || s[p] == 'e' || s[p] == 'E') flt = true;
                p++;
            }
            if (st == p) { bad = true; return {}; }
            std::string n(s.substr(st, p - st));
            if (flt) r = Json(strtod(n.c_str(), nullptr));
            else r = Json((long long)strtoll(n.c_str(), nullptr, 10));
        }
        depth--;
        return r;
    }
};
} // namespace

Json Json::parse(std::string_view text, bool *ok) {
    Parser ps{text};
    Json r = ps.val();
    ps.ws();
    bool good = !ps.bad && ps.p == text.size();
    if (ok) *ok = good;
    return good ? r : Json();
}

Json Json::parse_members(std::string_view text, std::string_view big, const std::function<void(const std::string &, Json &&, size_t, size_t)> &each, bool *ok) {
    Parser ps{text};
    Json rest = Json::obj();
    bool good = false;
    ps.ws();
    if (ps.p < text.size() && text[ps.p] == '{') {
        ps.p++;
        good = true;
        ps.ws();
        if (ps.p < text.size() && text[ps.p] == '}') ps.p++;
        else for (;;) {
            ps.ws();
            std::string k;
            if (!ps.str(k)) { good = false; break; }
            ps.ws();
            if (ps.p >= text.size() || text[ps.p] != ':') { good = false; break; }
            ps.p++;
            ps.ws();
            if (k == big && ps.p < text.size() && text[ps.p] == '{') {
                ps.p++;
                ps.ws();
                if (ps.p < text.size() && text[ps.p] == '}') ps.p++;
                else for (;;) {
                    ps.ws();
                    std::string mk;
                    if (!ps.str(mk)) { good = false; break; }
                    ps.ws();
                    if (ps.p >= text.size() || text[ps.p] != ':') { good = false; break; }
                    ps.p++;
                    ps.ws();
                    size_t vb = ps.p;
                    Json v = ps.val();
                    if (ps.bad) { good = false; break; }
                    each(mk, std::move(v), vb, ps.p);
                    ps.ws();
                    if (ps.p < text.size() && text[ps.p] == ',') { ps.p++; continue; }
                    if (ps.p < text.size() && text[ps.p] == '}') { ps.p++; break; }
                    good = false;
                    break;
                }
                if (!good) break;
                rest.set(k, Json::obj());
            } else {
                Json v = ps.val();
                if (ps.bad) { good = false; break; }
                rest.set(k, std::move(v));
            }
            ps.ws();
            if (ps.p < text.size() && text[ps.p] == ',') { ps.p++; continue; }
            if (ps.p < text.size() && text[ps.p] == '}') { ps.p++; break; }
            good = false;
            break;
        }
    }
    ps.ws();
    good = good && ps.p == text.size();
    if (ok) *ok = good;
    return good ? rest : Json();
}

// ============================================================ strings
std::string strip(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && isspace((unsigned char)s[a])) a++;
    while (b > a && isspace((unsigned char)s[b - 1])) b--;
    return std::string(s.substr(a, b - a));
}
std::string lower(std::string_view s) {
    std::string o(s);
    for (auto &c : o) if (c >= 'A' && c <= 'Z') c = c - 'A' + 'a';
    return o;
}
bool starts(std::string_view s, std::string_view p) { return s.substr(0, p.size()) == p; }
bool ends(std::string_view s, std::string_view p) { return s.size() >= p.size() && s.substr(s.size() - p.size()) == p; }
bool contains(std::string_view s, std::string_view part) { return s.find(part) != std::string_view::npos; }
std::vector<std::string> split(std::string_view s, char sep, bool skip_empty) {
    std::vector<std::string> o;
    size_t a = 0;
    for (;;) {
        size_t b = s.find(sep, a);
        std::string_view piece = s.substr(a, b == std::string_view::npos ? std::string_view::npos : b - a);
        if (!skip_empty || !piece.empty()) o.emplace_back(piece);
        if (b == std::string_view::npos) break;
        a = b + 1;
    }
    return o;
}
std::vector<std::string> split_ws(std::string_view s) {
    std::vector<std::string> o;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && isspace((unsigned char)s[i])) i++;
        size_t st = i;
        while (i < s.size() && !isspace((unsigned char)s[i])) i++;
        if (i > st) o.emplace_back(s.substr(st, i - st));
    }
    return o;
}
std::vector<std::string> lines(std::string_view s) {
    std::vector<std::string> o;
    size_t a = 0;
    while (a < s.size()) {
        size_t b = s.find_first_of("\r\n", a);
        if (b == std::string_view::npos) { o.emplace_back(s.substr(a)); break; }
        o.emplace_back(s.substr(a, b - a));
        a = b + 1;
        if (s[b] == '\r' && a < s.size() && s[a] == '\n') a++;
    }
    return o;
}
std::string join(const std::vector<std::string> &v, std::string_view sep) {
    std::string o;
    for (size_t k = 0; k < v.size(); k++) { if (k) o += sep; o += v[k]; }
    return o;
}
std::string replace_all(std::string s, std::string_view from, std::string_view to) {
    if (from.empty()) return s;
    size_t p = 0;
    while ((p = s.find(from, p)) != std::string::npos) { s.replace(p, from.size(), to); p += to.size(); }
    return s;
}
std::string fmt(const char *f, ...) {
    va_list ap, ap2;
    va_start(ap, f);
    va_copy(ap2, ap);
    int n = vsnprintf(nullptr, 0, f, ap);
    va_end(ap);
    std::string o(n > 0 ? n : 0, '\0');
    if (n > 0) vsnprintf(o.data(), n + 1, f, ap2);
    va_end(ap2);
    return o;
}
std::string shq(std::string_view s) {
    std::string o = "'";
    for (char c : s) { if (c == '\'') o += "'\\''"; else o += c; }
    return o + "'";
}

// ============================================================ files
std::string env(const char *name, std::string_view def) {
    const char *v = getenv(name);
    return v && *v ? std::string(v) : std::string(def);
}
std::string home() {
    if (const char *h = getenv("HOME"); h && *h) return h;
    if (passwd *pw = getpwuid(getuid())) return pw->pw_dir;
    return "/";
}
std::string config_home() { return env("XDG_CONFIG_HOME", home() + "/.config"); }
std::string data_home() { return env("XDG_DATA_HOME", home() + "/.local/share"); }
std::string runtime_dir() { return env("XDG_RUNTIME_DIR", "/run/user/" + std::to_string(getuid())); }
std::string expand_user(std::string_view p) {
    if (p == "~") return home();
    if (starts(p, "~/")) return home() + std::string(p.substr(1));
    return std::string(p);
}
bool read_file(const std::string &path, std::string &out, size_t max) {
    out.clear();
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    char buf[65536];
    for (;;) {
        ssize_t n = read(fd, buf, sizeof buf);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        out.append(buf, n);
        if (out.size() > max) break;
    }
    close(fd);
    return true;
}
std::string read_file(const std::string &path) { std::string o; read_file(path, o); return o; }
bool write_file(const std::string &path, std::string_view data, int mode) {
    std::string tmp = path + ".tmp-" + std::to_string(getpid());
    int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, mode);
    if (fd < 0) return false;
    size_t off = 0;
    while (off < data.size()) {
        ssize_t n = write(fd, data.data() + off, data.size() - off);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { close(fd); unlink(tmp.c_str()); return false; }
        off += n;
    }
    if (close(fd) != 0 || rename(tmp.c_str(), path.c_str()) != 0) { unlink(tmp.c_str()); return false; }
    return true;
}
bool exists(const std::string &path) { struct stat st; return stat(path.c_str(), &st) == 0; }
bool is_dir(const std::string &path) { struct stat st; return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode); }
bool is_file(const std::string &path) { struct stat st; return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode); }
bool mkdirs(const std::string &path, int mode) {
    if (path.empty()) return false;
    if (is_dir(path)) return true;
    std::string parent = dirname(path);
    if (!parent.empty() && parent != path && !is_dir(parent)) mkdirs(parent, mode);
    return mkdir(path.c_str(), mode) == 0 || errno == EEXIST;
}
std::vector<std::string> list_dir(const std::string &dir) {
    std::vector<std::string> o;
    if (DIR *d = opendir(dir.c_str())) {
        while (dirent *e = readdir(d)) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            o.emplace_back(e->d_name);
        }
        closedir(d);
    }
    std::sort(o.begin(), o.end());
    return o;
}
std::vector<std::string> glob_ext(const std::string &dir, std::string_view suffix) {
    std::vector<std::string> o;
    for (auto &n : list_dir(dir))
        if (ends(n, suffix) && n[0] != '.') o.push_back(dir + "/" + n);   // glob skips dot files
    return o;
}
std::string basename(std::string_view p) {
    size_t k = p.rfind('/');
    return std::string(k == std::string_view::npos ? p : p.substr(k + 1));
}
std::string dirname(std::string_view p) {
    size_t k = p.rfind('/');
    if (k == std::string_view::npos) return "";
    if (k == 0) return "/";
    return std::string(p.substr(0, k));
}

// ============================================================ processes
static void close_from(int lo) {
    long mx = sysconf(_SC_OPEN_MAX);
    for (int fd = lo; fd < (mx > 0 && mx < 65536 ? mx : 1024); fd++) close(fd);
}
static std::vector<std::string> merged_env(const std::vector<std::string> &extra) {
    std::vector<std::string> e;
    for (char **p = environ; p && *p; p++) {
        std::string_view kv(*p);
        bool over = false;
        for (auto &x : extra) {
            size_t eq = x.find('=');
            if (eq != std::string::npos && kv.size() > eq && kv.substr(0, eq + 1) == std::string_view(x).substr(0, eq + 1)) over = true;
        }
        if (!over) e.emplace_back(kv);
    }
    for (auto &x : extra) e.push_back(x);
    return e;
}
static uint64_t now_ms() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

Res sh(const std::vector<std::string> &argv, int timeout_s, const std::vector<std::string> &envx, const std::string *input,
       bool merge_err) {
    Res r;
    if (argv.empty()) return r;
    int outp[2], inp[2] = {-1, -1};
    if (pipe2(outp, O_CLOEXEC) != 0) return r;
    if (input && pipe2(inp, O_CLOEXEC) != 0) { close(outp[0]); close(outp[1]); return r; }
    std::vector<std::string> ev;
    std::vector<char *> envp;
    if (!envx.empty()) {
        ev = merged_env(envx);
        for (auto &s : ev) envp.push_back(s.data());
        envp.push_back(nullptr);
    }
    std::vector<char *> av;
    for (auto &a : argv) av.push_back(const_cast<char *>(a.c_str()));
    av.push_back(nullptr);
    pid_t pid = fork();
    if (pid < 0) { close(outp[0]); close(outp[1]); if (input) { close(inp[0]); close(inp[1]); } return r; }
    if (pid == 0) {
        signal(SIGPIPE, SIG_DFL);
        int devnull = open("/dev/null", O_RDWR);
        dup2(input ? inp[0] : devnull, 0);
        dup2(outp[1], 1);
        dup2(merge_err ? outp[1] : devnull, 2);
        close_from(3);
        if (!envx.empty()) environ = envp.data();
        execvp(av[0], av.data());
        _exit(127);
    }
    close(outp[1]);
    if (input) {
        close(inp[0]);
        // small inputs (passwords, file lists): write before reading; pipes hold 64 KiB
        size_t off = 0;
        signal(SIGPIPE, SIG_IGN);
        while (off < input->size()) {
            ssize_t n = write(inp[1], input->data() + off, input->size() - off);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            off += n;
        }
        close(inp[1]);
    }
    uint64_t deadline = now_ms() + (uint64_t)timeout_s * 1000;
    bool timed_out = false;
    char buf[65536];
    for (;;) {
        int64_t left = (int64_t)(deadline - now_ms());
        if (left <= 0) { timed_out = true; break; }
        pollfd pf{outp[0], POLLIN, 0};
        int pr = poll(&pf, 1, (int)std::min<int64_t>(left, 1000));
        if (pr < 0 && errno == EINTR) continue;
        if (pr == 0) continue;
        ssize_t n = read(outp[0], buf, sizeof buf);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        r.out.append(buf, n);
    }
    close(outp[0]);
    int st = 0;
    if (timed_out) {
        kill(pid, SIGKILL);
        waitpid(pid, &st, 0);
        return Res{127, ""};
    }
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    r.rc = WIFEXITED(st) ? WEXITSTATUS(st) : -(WIFSIGNALED(st) ? WTERMSIG(st) : 1);   // subprocess: -signal
    return r;
}
std::optional<std::string> out(const std::vector<std::string> &argv, int timeout_s) {
    Res r = sh(argv, timeout_s);
    if (r.rc != 0) return std::nullopt;
    return strip(r.out);
}
int run(const std::vector<std::string> &argv, int timeout_s) { return sh(argv, timeout_s).rc; }
std::string pyout(const std::vector<std::string> &argv, int timeout_s) { return strip(sh(argv, timeout_s).out); }
bool have(std::string_view binary) {
    for (auto &d : split(env("PATH", "/usr/bin"), ':')) {
        std::string p = d + "/" + std::string(binary);
        if (access(p.c_str(), X_OK) == 0) return true;
    }
    return false;
}
void parallel(const std::vector<std::function<void()>> &calls) {
    if (calls.size() == 1) { calls[0](); return; }
    std::vector<std::thread> th;
    for (size_t k = 1; k < calls.size(); k++) th.emplace_back(calls[k]);
    if (!calls.empty()) calls[0]();
    for (auto &t : th) t.join();
}
void parallel(std::initializer_list<std::function<void()>> calls) { parallel(std::vector<std::function<void()>>(calls)); }
bool detach(const std::vector<std::string> &argv) {
    if (argv.empty()) return false;
    pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        setsid();
        if (fork() != 0) _exit(0);
        int devnull = open("/dev/null", O_RDWR);
        dup2(devnull, 0); dup2(devnull, 1); dup2(devnull, 2);
        close_from(3);
        std::vector<char *> av;
        for (auto &a : argv) av.push_back(const_cast<char *>(a.c_str()));
        av.push_back(nullptr);
        execvp(av[0], av.data());
        _exit(127);
    }
    int st;
    waitpid(pid, &st, 0);
    return true;
}

// ============================================================ KConfig
static std::string kunescape(std::string_view v) {
    std::string o;
    for (size_t k = 0; k < v.size(); k++) {
        if (v[k] == '\\' && k + 1 < v.size()) {
            char c = v[k + 1];
            const char *m = c == 's' ? " " : c == 't' ? "\t" : c == 'n' ? "\n" : c == 'r' ? "\r" : c == '\\' ? "\\" : nullptr;
            if (m) { o += m; k++; continue; }
        }
        o += v[k];
    }
    return o;
}
static std::vector<std::string> kfiles(std::string_view name) {
    if (starts(name, "/")) return {std::string(name)};
    std::string h = config_home();
    std::vector<std::string> o{h + "/" + std::string(name), h + "/kdedefaults/" + std::string(name)};
    for (auto &d : split(env("XDG_CONFIG_DIRS", "/etc/xdg"), ':', true)) o.push_back(d + "/" + std::string(name));
    return o;
}
std::string kread(const std::string &file, const std::string &group, const std::string &key, const std::string &def) {
    std::string header;
    for (auto &g : split(group, '\x1d')) header += "[" + g + "]";
    for (auto &path : kfiles(file)) {
        std::string data;
        if (!read_file(path, data)) continue;
        bool inside = false;
        for (auto &raw : lines(data)) {
            std::string line = strip(raw);
            if (starts(line, "[")) { inside = line == header; continue; }
            if (!inside || starts(line, "#")) continue;
            size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string k = strip(std::string_view(line).substr(0, eq));
            if (ends(k, "]")) if (size_t m = k.find("[$"); m != std::string::npos) k = k.substr(0, m);
            if (k == key) {
                std::string v = strip(std::string_view(line).substr(eq + 1));
                return v.find('\\') != std::string::npos ? kunescape(v) : v;
            }
        }
    }
    return strip(def);
}
bool kwrite_typed(const std::string &file, const std::string &group, const std::string &key, const std::string &val,
                  const std::string &type, bool notify) {
    std::vector<std::string> a{"kwriteconfig6", "--file", file};
    if (notify) a.push_back("--notify");
    for (auto &g : split(group, '\x1d')) { a.push_back("--group"); a.push_back(g); }
    a.push_back("--key"); a.push_back(key);
    if (!type.empty()) { a.push_back("--type"); a.push_back(type); }
    a.push_back(val);
    return sh(a).rc == 0;
}
bool kwrite(const std::string &file, const std::string &group, const std::string &key, const std::string &val, bool notify) {
    return kwrite_typed(file, group, key, val, "", notify);
}
const Ini::Group *Ini::group(std::string_view name) const {
    for (auto &g : groups) if (g.name == name) return &g;
    return nullptr;
}
std::string Ini::get(std::string_view gname, std::string_view key, std::string_view def) const {
    if (auto *g = group(gname))
        for (auto &kv : g->kv) if (kv.first == key) return kv.second;
    return std::string(def);
}
bool Ini::has(std::string_view gname, std::string_view key) const {
    if (auto *g = group(gname)) for (auto &kv : g->kv) if (kv.first == key) return true;
    return false;
}
Ini read_ini(const std::string &path, bool *ex) {
    Ini ini;
    std::string data;
    bool ok = read_file(path, data);
    if (ex) *ex = ok;
    Ini::Group *cur = nullptr;
    for (auto &raw : lines(data)) {
        std::string line = strip(raw);
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        if (line[0] == '[' && line.back() == ']') {
            std::string name = line.substr(1, line.size() - 2);
            cur = nullptr;
            for (auto &g : ini.groups) if (g.name == name) cur = &g;
            if (!cur) { ini.groups.push_back({name, {}}); cur = &ini.groups.back(); }
            continue;
        }
        if (!cur) continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = strip(std::string_view(line).substr(0, eq)), v = strip(std::string_view(line).substr(eq + 1));
        bool found = false;
        for (auto &kv : cur->kv) if (kv.first == k) { kv.second = v; found = true; }
        if (!found) cur->kv.emplace_back(k, v);
    }
    return ini;
}

// ============================================================ i18n
std::string locale_code() {
    for (const char *k : {"DELAYOS_LANG", "LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"}) {
        std::string v = env(k);
        v = split(v, ':')[0];
        v = split(v, '.')[0];
        v = split(v, '@')[0];
        if (!v.empty() && v != "C" && v != "POSIX") return replace_all(v, "-", "_");
    }
    return "en_US";
}
static std::vector<std::string> lang_chain(const std::string &code) {
    std::string ll = lower(split(code, '_')[0]);
    if (ll == "ko") return {};
    std::vector<std::string> o;
    if (contains(code, "_")) { o.push_back(code); o.push_back(replace_all(code, "_", "-")); }
    o.push_back(ll);
    if (std::find(o.begin(), o.end(), "en") == o.end()) o.push_back("en");
    return o;
}
namespace {
// A translation table is one flat JSON object, Korean text -> translation (en.json: 3,342 lines, 276 KB). As a Json
// object it was a vector: Json::set looked through every earlier key while parsing and tr() through half of them
// for every string, which cost 4.5 ms of a 21 ms start (7800X3D, 2026-12-25). Here: one pass into a hash table.
// 번역표는 해시 표로 읽어요. 전에는 줄마다 앞의 모든 줄과 비교해서 앱이 뜨는 시간의 1/5 을 썼어요.
// The strings are views into the file text itself (kept in buf); only a string with an escape (64 of 6,684 in
// en.json) is copied, into own.
struct Table {
    std::vector<char> buf;          // the file; a vector, so that moving the Table keeps the views valid
    std::deque<std::string> own;    // unescaped copies
    std::unordered_map<std::string_view, std::string_view> m;
    // Never copied: a copy's views would still point into the original's text. (std::deque's move is not
    // noexcept, so without these a growing std::vector<Table> copies; that showed English in a Japanese
    // Settings window, 2026-12-25.)
    Table() = default;
    Table(const Table &) = delete;
    Table &operator=(const Table &) = delete;
    Table(Table &&) noexcept = default;
    Table &operator=(Table &&) noexcept = default;
    const std::string_view *get(std::string_view k) const {
        auto it = m.find(k);
        return it == m.end() ? nullptr : &it->second;
    }
    bool tok(Parser &ps, std::string_view &out) {
        const std::string_view s = ps.s;
        if (ps.p >= s.size() || s[ps.p] != '"') return false;
        size_t q = ps.p + 1;
        while (q < s.size() && s[q] != '"' && s[q] != '\\') q++;
        if (q >= s.size()) return false;
        if (s[q] == '"') { out = s.substr(ps.p + 1, q - ps.p - 1); ps.p = q + 1; return true; }
        std::string &o = own.emplace_back();
        if (!ps.str(o)) return false;
        out = o;
        return true;
    }
    // same result as Json::parse + is_obj(): false for anything that is not one valid JSON object
    bool parse(std::string_view data) {
        buf.assign(data.begin(), data.end());
        std::string_view text(buf.data(), buf.size());
        Parser ps{text};
        ps.ws();
        if (ps.p >= text.size() || text[ps.p] != '{') return false;
        ps.p++;
        m.reserve(text.size() / 64);
        ps.ws();
        if (ps.p < text.size() && text[ps.p] == '}') ps.p++;
        else
            for (;;) {
                ps.ws();
                std::string_view k, v;
                if (!tok(ps, k)) return false;
                ps.ws();
                if (ps.p >= text.size() || text[ps.p] != ':') return false;
                ps.p++;
                ps.ws();
                if (ps.p < text.size() && text[ps.p] == '"') {
                    if (!tok(ps, v)) return false;
                    m.insert_or_assign(k, v);   // a repeated key: the last one counts
                } else {
                    ps.val();                   // not a string: never a translation
                    if (ps.bad) return false;
                    m.erase(k);
                }
                ps.ws();
                if (ps.p < text.size() && text[ps.p] == ',') { ps.p++; continue; }
                if (ps.p < text.size() && text[ps.p] == '}') { ps.p++; break; }
                return false;
            }
        ps.ws();
        return ps.p == text.size();
    }
};
struct Tables {
    std::vector<std::pair<std::string, Table>> t;
    bool korean = false;
};
Tables &tables() {
    static Tables T;
    static std::once_flag once;
    std::call_once(once, [] {
        auto chain = lang_chain(locale_code());
        T.korean = chain.empty();
        std::string dir = env("DELAYOS_I18N_DIR", "/usr/share/delayos/i18n");
        for (auto &n : chain) {
            std::string data;
            if (!read_file(dir + "/" + n + ".json", data)) continue;
            Table tb;
            if (tb.parse(data)) T.t.emplace_back(n, std::move(tb));
        }
    });
    return T;
}
} // namespace
bool korean() { return tables().korean; }
std::string tr(std::string_view ko) {
    auto &T = tables();
    if (T.korean || ko.empty()) return std::string(ko);
    for (auto &[n, t] : T.t)
        if (auto *v = t.get(ko)) return std::string(*v);
    return std::string(ko);
}
std::string T(std::string_view ko, std::string_view en) {
    auto &Tb = tables();
    if (Tb.korean) return std::string(ko);
    for (auto &[n, t] : Tb.t) {
        if (n == "en") break;
        if (auto *v = t.get(ko)) return std::string(*v);
    }
    return std::string(en);
}

// ============================================================ .desktop
namespace {
struct LangKeys {
    std::vector<std::string> name_keys, keep;
    std::string lc;
};
const LangKeys &lk() {
    static LangKeys L = [] {
        LangKeys l;
        l.lc = locale_code();
        std::string ll = split(l.lc, '_')[0];
        if (!starts(l.lc, "en")) l.name_keys = {"Name[" + l.lc + "]", "Name[" + ll + "]", "Name"};
        else l.name_keys = {"Name"};
        l.keep = {"[" + l.lc + "]", "[" + ll + "]", "[" + replace_all(l.lc, "_", "-") + "]"};
        return l;
    }();
    return L;
}
} // namespace
const std::vector<std::string> &desktop_dirs() {
    static std::vector<std::string> d = {home() + "/.local/share/applications", "/usr/local/share/applications",
                                         "/usr/share/applications", "/var/lib/flatpak/exports/share/applications",
                                         home() + "/.local/share/flatpak/exports/share/applications"};
    return d;
}
bool parse_desktop(const std::string &path, Entry &e) {
    e.clear();
    std::string data;
    if (!read_file(path, data)) return false;
    auto &L = lk();
    std::string section;
    for (auto &line0 : split(data, '\n')) {
        std::string_view line = line0;
        if (starts(line, "[")) { section = strip(line); continue; }
        if (section != "[Desktop Entry]" || starts(line, "#")) continue;
        size_t eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        std::string k = strip(line.substr(0, eq));
        size_t b = k.find('[');
        if (b != std::string::npos && b > 0) {
            std::string tail = k.substr(b);
            bool keep = std::find(L.keep.begin(), L.keep.end(), tail) != L.keep.end() || (b + 1 < k.size() && k[b + 1] == '$');
            if (!keep) continue;
        }
        e[k] = strip(line.substr(eq + 1));
    }
    return true;
}
std::string eget(const Entry &e, std::string_view key, std::string_view def) {
    auto it = e.find(key);
    return it != e.end() ? it->second : std::string(def);
}
std::string name_of(const Entry &e) {
    for (auto &k : lk().name_keys) if (auto it = e.find(k); it != e.end() && !it->second.empty()) return it->second;
    return "";
}
std::string loc(const Entry &e, std::string_view key, std::string_view def) {
    auto &L = lk();
    if (!starts(L.lc, "en")) {
        std::string k1 = std::string(key) + "[" + L.lc + "]", k2 = std::string(key) + "[" + split(L.lc, '_')[0] + "]";
        for (auto &k : {k1, k2}) if (auto it = e.find(k); it != e.end() && !it->second.empty()) return it->second;
    }
    return eget(e, key, def);
}
// shlex.split (POSIX mode), enough for Exec lines; false on an unclosed quote
static bool shlex_split(std::string_view s, std::vector<std::string> &o) {
    o.clear();
    std::string cur;
    bool in = false;
    char q = 0;
    for (size_t k = 0; k < s.size(); k++) {
        char c = s[k];
        if (q == '\'') { if (c == '\'') q = 0; else cur += c; continue; }
        if (q == '"') {
            if (c == '"') q = 0;
            else if (c == '\\' && k + 1 < s.size() && strchr("\\\"$`\n", s[k + 1])) cur += s[++k];
            else cur += c;
            continue;
        }
        if (isspace((unsigned char)c)) { if (in) { o.push_back(cur); cur.clear(); in = false; } continue; }
        in = true;
        if (c == '\'' || c == '"') q = c;
        else if (c == '\\' && k + 1 < s.size()) cur += s[++k];
        else cur += c;
    }
    if (q) return false;
    if (in) o.push_back(cur);
    return true;
}
std::string exec_base(const Entry &e) {
    std::string ex = eget(e, "Exec");
    std::vector<std::string> parts, all;
    if (shlex_split(ex, all)) { for (auto &p : all) if (!starts(p, "%")) parts.push_back(p); }
    else parts = split_ws(ex);
    while (!parts.empty() && (parts[0] == "env" || contains(parts[0], "="))) parts.erase(parts.begin());
    if (!parts.empty() && parts[0] == "flatpak" && !contains(ex, "--command")) return lower(split(parts.back(), '.').back());
    return parts.empty() ? "" : basename(parts[0]);
}

} // namespace sk

namespace sk {
// syskit.pacman_names: "name-version-release" directories in pacman's local database (about 1 ms against a
// pacman process's 20 to 40); pacman -Qq when the database cannot be read
std::set<std::string> pacman_names() {
    std::set<std::string> names;
    for (auto &d : list_dir("/var/lib/pacman/local")) {
        size_t a = d.rfind('-');
        if (a == std::string::npos || a == 0) continue;
        size_t b = d.rfind('-', a - 1);
        if (b == std::string::npos || b == 0) continue;
        names.insert(d.substr(0, b));
    }
    if (names.empty())
        for (auto &l : lines(sh({"pacman", "-Qq"}, 20).out)) if (!strip(l).empty()) names.insert(strip(l));
    return names;
}
} // namespace sk
