// 하는 일: util.h 의 구현이에요 (번역, % 서식, 경로, 크기·날짜 글자, 명령 실행, JSON, MD5).
// 부르는 곳: src/files/core/*.cpp.
#include "util.h"

#include <dirent.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <mutex>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace dsf::core {

// ================================================================ % formatting
namespace {
std::string fmt_one(const Arg &a, std::string_view flags, int width, int prec, char conv) {
    char spec[32];
    std::string f = "%";
    f += flags;
    if (width > 0) f += std::to_string(width);
    if (prec >= 0) { f += "."; f += std::to_string(prec); }
    std::string out;
    switch (conv) {
    case 'd': case 'i': {
        long long v = a.k == Arg::I ? a.i : a.k == Arg::F ? (long long)a.f : atoll(a.s.c_str());
        f += "lld"; snprintf(spec, sizeof spec, "%s", f.c_str());
        char buf[64]; snprintf(buf, sizeof buf, spec, v); out = buf; break;
    }
    case 'f': {
        double v = a.k == Arg::F ? a.f : a.k == Arg::I ? (double)a.i : atof(a.s.c_str());
        f += "f"; char buf[128]; snprintf(buf, sizeof buf, f.c_str(), v); out = buf; break;
    }
    default: {
        std::string v = a.k == Arg::S ? a.s : a.k == Arg::I ? std::to_string(a.i) : [&] {
            char b[64]; snprintf(b, sizeof b, "%g", a.f); return std::string(b); }();
        if (prec >= 0 && (size_t)prec < v.size()) v.resize(prec);
        if (width > 0 && v.size() < (size_t)width) {
            bool left = flags.find('-') != std::string_view::npos;
            std::string pad(width - v.size(), ' ');
            v = left ? v + pad : pad + v;
        }
        out = v;
    }
    }
    return out;
}
template <class Get>
std::string pyfmt_impl(std::string_view f, Get get) {
    std::string out;
    size_t idx = 0;
    for (size_t i = 0; i < f.size(); i++) {
        char c = f[i];
        if (c != '%') { out += c; continue; }
        if (i + 1 < f.size() && f[i + 1] == '%') { out += '%'; i++; continue; }
        size_t j = i + 1;
        std::string name;
        if (j < f.size() && f[j] == '(') {
            size_t e = f.find(')', j);
            if (e == std::string_view::npos) { out += f.substr(i); break; }
            name = std::string(f.substr(j + 1, e - j - 1));
            j = e + 1;
        }
        size_t fs = j;
        while (j < f.size() && strchr("-+ 0#", f[j])) j++;
        std::string_view flags = f.substr(fs, j - fs);
        int width = 0, prec = -1;
        while (j < f.size() && isdigit((unsigned char)f[j])) width = width * 10 + (f[j++] - '0');
        if (j < f.size() && f[j] == '.') { j++; prec = 0; while (j < f.size() && isdigit((unsigned char)f[j])) prec = prec * 10 + (f[j++] - '0'); }
        if (j >= f.size()) { out += f.substr(i); break; }
        char conv = f[j];
        const Arg *a = get(name, idx);
        if (!a) { out += f.substr(i, j - i + 1); i = j; continue; }
        out += fmt_one(*a, flags, width, prec, conv);
        i = j;
    }
    return out;
}
} // namespace
// "을(를)" -> 을 or 를 by the last sound before it (quotes and brackets are skipped); other particles are not used in our texts
std::string josa(std::string s) {
    static const std::string key = "을(를)";
    size_t p;
    size_t from = 0;
    while ((p = s.find(key, from)) != std::string::npos) {
        size_t e = p;
        // skip closing marks backwards (UTF-8: ” = E2 80 9D, ’ = E2 80 99, ) ] " ')
        for (;;) {
            if (e >= 3 && (unsigned char)s[e - 3] == 0xE2 && (unsigned char)s[e - 2] == 0x80 && ((unsigned char)s[e - 1] == 0x9D || (unsigned char)s[e - 1] == 0x99)) { e -= 3; continue; }
            if (e >= 1 && strchr("\")]'>", s[e - 1])) { e--; continue; }
            break;
        }
        bool batchim = true;   // unknown: "을"
        if (e >= 3 && (unsigned char)s[e - 3] >= 0xEA && (unsigned char)s[e - 3] <= 0xED) {   // a Hangul syllable (3 bytes)
            unsigned cp = ((unsigned char)s[e - 3] & 0x0F) << 12 | ((unsigned char)s[e - 2] & 0x3F) << 6 | ((unsigned char)s[e - 1] & 0x3F);
            if (cp >= 0xAC00 && cp <= 0xD7A3) batchim = (cp - 0xAC00) % 28 != 0;
        } else if (e >= 1) {
            char c = (char)tolower((unsigned char)s[e - 1]);
            if (c >= '0' && c <= '9') batchim = !strchr("2459", c);
            else if (c >= 'a' && c <= 'z') batchim = strchr("lmnr", c) != nullptr;   // the letter's Korean name ends in a consonant only for l(엘) m(엠) n(엔) r(알)
        }
        s.replace(p, key.size(), batchim ? "을" : "를");
        from = p + 3;
    }
    return s;
}

std::string pyfmt(std::string_view f, const std::vector<Arg> &pos) {
    return josa(pyfmt_impl(f, [&](const std::string &, size_t &idx) -> const Arg * { return idx < pos.size() ? &pos[idx++] : nullptr; }));
}
std::string pyfmt_named(std::string_view f, const std::map<std::string, Arg, std::less<>> &named) {
    return josa(pyfmt_impl(f, [&](const std::string &n, size_t &) -> const Arg * { auto it = named.find(n); return it == named.end() ? nullptr : &it->second; }));
}

// ================================================================ paths
std::string env(const char *name, std::string_view def) {
    const char *v = getenv(name);
    return v && *v ? std::string(v) : std::string(def);
}
std::string home() {
    static std::string h = [] {
        std::string v = env("HOME");
        if (v.empty()) { struct passwd *pw = getpwuid(getuid()); if (pw) v = pw->pw_dir; }
        return v.empty() ? std::string("/") : v;
    }();
    return h;
}
std::string xdg(const char *var, const char *under_home) {
    std::string v = env(var);
    return v.empty() ? home() + "/" + under_home : v;
}
std::string basename(std::string_view p) {
    size_t s = p.rfind('/');
    return std::string(s == std::string_view::npos ? p : p.substr(s + 1));
}
std::string dirname(std::string_view p) {
    size_t s = p.rfind('/');
    if (s == std::string_view::npos) return "";
    std::string_view head = p.substr(0, s + 1);
    // strip trailing slashes unless it is all slashes
    size_t e = head.size();
    while (e > 0 && head[e - 1] == '/') e--;
    return e == 0 ? std::string(head) : std::string(head.substr(0, e));
}
std::string rstrip_slash(std::string_view p) {
    size_t e = p.size();
    while (e > 0 && p[e - 1] == '/') e--;
    return std::string(p.substr(0, e));
}
std::string join(std::string_view a, std::string_view b) {
    if (!b.empty() && b[0] == '/') return std::string(b);
    if (a.empty()) return std::string(b);
    std::string r(a);
    if (r.back() != '/') r += '/';
    r += b;
    return r;
}
std::string normpath(std::string_view p) {
    if (p.empty()) return ".";
    int initial = p[0] == '/' ? 1 : 0;
    if (initial && p.size() > 1 && p[1] == '/' && (p.size() == 2 || p[2] != '/')) initial = 2;
    std::vector<std::string> comps;
    for (auto &c : split(p, '/')) {
        if (c.empty() || c == ".") continue;
        if (c != ".." || (!initial && comps.empty()) || (!comps.empty() && comps.back() == "..")) comps.push_back(c);
        else if (!comps.empty()) comps.pop_back();
    }
    std::string r(initial, '/');
    for (size_t i = 0; i < comps.size(); i++) { if (i) r += '/'; r += comps[i]; }
    return r.empty() ? "." : r;
}
std::string abspath(std::string_view p) {
    if (!p.empty() && p[0] == '/') return normpath(p);
    char buf[4096];
    std::string cwd = getcwd(buf, sizeof buf) ? buf : "/";
    return normpath(join(cwd, p));
}
std::pair<std::string, std::string> splitext(std::string_view name) {
    size_t sep = name.rfind('/');
    size_t dot = name.rfind('.');
    if (dot != std::string_view::npos && (sep == std::string_view::npos || dot > sep)) {
        size_t fi = sep == std::string_view::npos ? 0 : sep + 1;
        // only dots before it (".bashrc", "..x"): no extension
        for (size_t i = fi; i < dot; i++)
            if (name[i] != '.') return {std::string(name.substr(0, dot)), std::string(name.substr(dot))};
    }
    return {std::string(name), ""};
}
bool lexists(const std::string &p) { struct stat st; return lstat(p.c_str(), &st) == 0; }
bool exists(const std::string &p) { struct stat st; return stat(p.c_str(), &st) == 0; }
bool is_dir(const std::string &p) { struct stat st; return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode); }
bool is_link(const std::string &p) { struct stat st; return lstat(p.c_str(), &st) == 0 && S_ISLNK(st.st_mode); }
bool is_real_dir(const std::string &p) { struct stat st; return lstat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode); }
bool starts(std::string_view s, std::string_view p) { return s.size() >= p.size() && s.compare(0, p.size(), p) == 0; }
bool ends(std::string_view s, std::string_view p) { return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0; }
std::string lower_ascii(std::string_view s) {
    std::string r(s);
    for (auto &c : r) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return r;
}
std::string strip(std::string_view s) {
    size_t b = 0, e = s.size();
    while (b < e && isspace((unsigned char)s[b])) b++;
    while (e > b && isspace((unsigned char)s[e - 1])) e--;
    return std::string(s.substr(b, e - b));
}
std::vector<std::string> split(std::string_view s, char sep) {
    std::vector<std::string> r;
    size_t b = 0;
    for (;;) {
        size_t e = s.find(sep, b);
        r.emplace_back(s.substr(b, e == std::string_view::npos ? std::string_view::npos : e - b));
        if (e == std::string_view::npos) break;
        b = e + 1;
    }
    return r;
}
std::vector<std::string> list_dir(const std::string &dir, bool *ok) {
    std::vector<std::string> r;
    int fd = open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) { if (ok) *ok = false; return r; }
    DIR *d = fdopendir(fd);
    if (!d) { close(fd); if (ok) *ok = false; return r; }
    while (struct dirent *e = readdir(d)) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        r.emplace_back(e->d_name);
    }
    closedir(d);
    if (ok) *ok = true;
    return r;
}
bool read_file(const std::string &path, std::string &out, size_t max) {
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    out.clear();
    char buf[65536];
    for (;;) {
        ssize_t n = read(fd, buf, sizeof buf);
        if (n < 0) { if (errno == EINTR) continue; close(fd); return false; }
        if (n == 0) break;
        out.append(buf, n);
        if (out.size() >= max) { out.resize(max); break; }
    }
    close(fd);
    return true;
}
bool write_file_atomic(const std::string &path, std::string_view data, int mode) {
    std::string tmp = path + ".tmp." + std::to_string(getpid());
    int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, mode);
    if (fd < 0) return false;
    size_t off = 0;
    while (off < data.size()) {
        ssize_t n = write(fd, data.data() + off, data.size() - off);
        if (n < 0) { if (errno == EINTR) continue; close(fd); unlink(tmp.c_str()); return false; }
        off += n;
    }
    if (fsync(fd) != 0 || close(fd) != 0) { unlink(tmp.c_str()); return false; }
    if (rename(tmp.c_str(), path.c_str()) != 0) { unlink(tmp.c_str()); return false; }
    return true;
}
bool makedirs(const std::string &path, int mode) {
    if (path.empty()) return false;
    if (is_dir(path)) return true;
    std::string parent = dirname(rstrip_slash(path));
    if (!parent.empty() && parent != path && !is_dir(parent) && !makedirs(parent, mode)) return false;
    if (mkdir(path.c_str(), mode) == 0) return true;
    return errno == EEXIST && is_dir(path);
}
std::string url_quote(std::string_view s, std::string_view safe) {
    static const char *hex = "0123456789ABCDEF";
    std::string r;
    for (unsigned char c : s) {
        if (isalnum(c) || c == '_' || c == '.' || c == '-' || c == '~' || (c < 128 && safe.find((char)c) != std::string_view::npos)) r += (char)c;
        else { r += '%'; r += hex[c >> 4]; r += hex[c & 15]; }
    }
    return r;
}
std::string url_unquote(std::string_view s) {
    std::string r;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size() && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
            r += (char)strtol(std::string(s.substr(i + 1, 2)).c_str(), nullptr, 16);
            i += 2;
        } else r += s[i];
    }
    return r;
}
// QUrl::fromLocalFile(p).toString(FullyEncoded): unreserved, sub-delims, ':' '@' '/' stay; the rest is %XX
std::string file_uri(const std::string &path) {
    return "file://" + url_quote(path, "/!$&'()*+,;=:@");
}

// ---------------------------------------------------------------- MD5 (RFC 1321), for thumbnail names
std::string md5_hex(std::string_view data) {
    static const uint32_t K[64] = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
        0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
        0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
        0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
        0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
        0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
        0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
        0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
    static const int R[64] = {7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
                              4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};
    uint32_t h0 = 0x67452301, h1 = 0xefcdab89, h2 = 0x98badcfe, h3 = 0x10325476;
    std::string m(data);
    uint64_t bits = (uint64_t)data.size() * 8;
    m += (char)0x80;
    while (m.size() % 64 != 56) m += (char)0;
    for (int i = 0; i < 8; i++) m += (char)((bits >> (8 * i)) & 0xff);
    for (size_t off = 0; off < m.size(); off += 64) {
        uint32_t w[16];
        for (int i = 0; i < 16; i++)
            w[i] = (uint32_t)(unsigned char)m[off + i * 4] | ((uint32_t)(unsigned char)m[off + i * 4 + 1] << 8) |
                   ((uint32_t)(unsigned char)m[off + i * 4 + 2] << 16) | ((uint32_t)(unsigned char)m[off + i * 4 + 3] << 24);
        uint32_t a = h0, b = h1, c = h2, d = h3;
        for (int i = 0; i < 64; i++) {
            uint32_t f; int g;
            if (i < 16) { f = (b & c) | (~b & d); g = i; }
            else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) % 16; }
            else if (i < 48) { f = b ^ c ^ d; g = (3 * i + 5) % 16; }
            else { f = c ^ (b | ~d); g = (7 * i) % 16; }
            uint32_t t = d; d = c; c = b;
            uint32_t x = a + f + K[i] + w[g];
            b = b + ((x << R[i]) | (x >> (32 - R[i])));
            a = t;
        }
        h0 += a; h1 += b; h2 += c; h3 += d;
    }
    char out[33];
    uint32_t hs[4] = {h0, h1, h2, h3};
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) snprintf(out + i * 8 + j * 2, 3, "%02x", (hs[i] >> (8 * j)) & 0xff);
    return std::string(out, 32);
}

// ================================================================ errors
Error Error::sys(int e, std::string file) { Error r; r.no = e ? e : EIO; r.msg = errtext(r.no); r.filename = std::move(file); return r; }
std::string errtext(int e) {
    switch (e) {
    case EACCES: case EPERM: return tr("권한이 없어요");
    case ENOSPC: case EDQUOT: return tr("저장 공간이 부족해요");
    case ENOENT: return tr("파일이나 폴더를 찾을 수 없어요");
    case EEXIST: return tr("같은 이름이 이미 있어요");
    case EROFS: return tr("읽기 전용 드라이브라 바꿀 수 없어요");
    case EBUSY: case ETXTBSY: return tr("사용 중이라 바꿀 수 없어요");
    case ENAMETOOLONG: return tr("이름이 너무 길어요");
    case EINVAL: case EILSEQ: return tr("이 드라이브에서 쓸 수 없는 이름이에요");
    case ENOTEMPTY: return tr("폴더가 비어 있지 않아요");
    case EFBIG: return tr("이 드라이브에 넣기에는 파일이 너무 커요");
    case EIO: case ENXIO: case ENODEV: case ESTALE: case ENOTCONN: return tr("드라이브를 읽거나 쓰지 못했어요");
    default: return tr("작업을 마치지 못했어요");
    }
}
std::string Error::shown() const {
    if (cancelled) return "";
    if (no && !filename.empty()) return "\xe2\x80\x9c" + basename(filename) + "\xe2\x80\x9d: " + msg;
    return msg;
}

// ================================================================ human texts
std::string human_size(int64_t n) {
    if (n < 1000) return pyfmt(tr("%d바이트"), {n});
    double v = (double)n;
    for (const char *unit : {"KB", "MB", "GB", "TB"}) {
        v /= 1024.0;
        if (v < 1000 || !strcmp(unit, "TB")) {
            char b[64];
            // Python "%.0f" / "%.1f" round half to even like C printf: same output
            snprintf(b, sizeof b, v >= 100 ? "%.0f %s" : "%.1f %s", v, unit);
            return b;
        }
    }
    return "";
}
std::string group_digits(int64_t n) {
    std::string s = std::to_string(n < 0 ? -n : n), r;
    int c = 0;
    for (size_t i = s.size(); i-- > 0;) { r += s[i]; if (++c % 3 == 0 && i) r += ','; }
    if (n < 0) r += '-';
    std::reverse(r.begin(), r.end());
    return r;
}
std::string human_time(double ts, bool long_form) {
    if (!ts) return "";
    time_t t = (time_t)std::floor(ts);
    struct tm lt;
    localtime_r(&t, &lt);
    if (long_form) {
        static const char *week[] = {"월요일", "화요일", "수요일", "목요일", "금요일", "토요일", "일요일"};
        int wd = (lt.tm_wday + 6) % 7;                // Python weekday(): Monday 0
        std::string ap = lt.tm_hour < 12 ? tr("오전") : tr("오후");
        int h = lt.tm_hour % 12 ? lt.tm_hour % 12 : 12;
        return pyfmt_named(tr("%(y)d년 %(m)d월 %(d)d일 %(wd)s %(ap)s %(h)d:%(min)02d"),
                     {{"y", lt.tm_year + 1900}, {"m", lt.tm_mon + 1}, {"d", lt.tm_mday}, {"wd", tr(week[wd])},
                      {"ap", ap}, {"h", h}, {"min", lt.tm_min}});
    }
    // today / yesterday worked out once a second (called once per file of a listing)
    static std::mutex mu;
    static time_t last = 0;
    static int today[3], yest[3];
    {
        std::lock_guard<std::mutex> g(mu);
        time_t now = time(nullptr);
        if (now != last) {
            last = now;
            struct tm n; localtime_r(&now, &n);
            today[0] = n.tm_year; today[1] = n.tm_mon; today[2] = n.tm_mday;
            struct tm y = n; y.tm_mday -= 1; y.tm_isdst = -1; mktime(&y);
            yest[0] = y.tm_year; yest[1] = y.tm_mon; yest[2] = y.tm_mday;
        }
    }
    if (lt.tm_year == today[0] && lt.tm_mon == today[1] && lt.tm_mday == today[2])
        return pyfmt(tr("오늘, %02d:%02d"), {lt.tm_hour, lt.tm_min});
    if (lt.tm_year == yest[0] && lt.tm_mon == yest[1] && lt.tm_mday == yest[2])
        return pyfmt(tr("어제, %02d:%02d"), {lt.tm_hour, lt.tm_min});
    if (lt.tm_year == today[0])
        return pyfmt(tr("%d월 %d일, %02d:%02d"), {lt.tm_mon + 1, lt.tm_mday, lt.tm_hour, lt.tm_min});
    return pyfmt("%d. %d. %d.", {lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday});
}

// ================================================================ places
const std::vector<Special> &specials() {
    static std::vector<Special> S = [] {
        std::string h = home();
        std::map<std::string, std::string> vals;
        std::string cfg, data;
        if (read_file(xdg("XDG_CONFIG_HOME", ".config") + "/user-dirs.dirs", data)) {
            for (auto &line0 : split(data, '\n')) {
                std::string line = strip(line0);
                // XDG_(\w+)_DIR="(.*)"
                if (!starts(line, "XDG_")) continue;
                size_t e = line.find("_DIR=\"");
                if (e == std::string::npos || line.size() < e + 7 || line.back() != '"') continue;
                std::string key = line.substr(4, e - 4), val = line.substr(e + 6, line.size() - e - 7);
                size_t p;
                while ((p = val.find("$HOME")) != std::string::npos) val.replace(p, 5, h);
                vals[key] = val;
            }
        }
        std::vector<std::string> sn = split(tr("내 파일|바탕 화면|문서|다운로드|사진|음악|동영상"), '|');
        if (sn.size() != 7) sn = split("내 파일|바탕 화면|문서|다운로드|사진|음악|동영상", '|');
        std::vector<Special> out{{h, sn[0], "home"}};
        const char *keys[] = {"DESKTOP", "DOCUMENTS", "DOWNLOAD", "PICTURES", "MUSIC", "VIDEOS"};
        const char *defs[] = {"Desktop", "Documents", "Downloads", "Pictures", "Music", "Videos"};
        const char *glyphs[] = {"monitor", "file-text", "download", "image", "music", "video"};
        for (int i = 0; i < 6; i++) {
            auto it = vals.find(keys[i]);
            std::string p = it != vals.end() ? it->second : h + "/" + defs[i];
            if (rstrip_slash(p) == h) p = normpath(p);
            bool dup = false;
            for (auto &s : out) if (s.path == p) dup = true;
            if (!dup) out.push_back({p, sn[i + 1], glyphs[i]});
        }
        return out;
    }();
    return S;
}
std::string display_name(const std::string &path) {
    for (auto &s : specials()) if (s.path == path) return s.name;
    if (path == TRASH_URL) return tr("휴지통");
    std::string b = basename(rstrip_slash(path));
    return b.empty() ? "/" : b;
}

// ================================================================ processes
Proc run(const std::vector<std::string> &argv, int timeout_s) {
    Proc r;
    if (argv.empty()) return r;
    int po[2], pe[2];
    if (pipe2(po, O_CLOEXEC) < 0) return r;
    if (pipe2(pe, O_CLOEXEC) < 0) { close(po[0]); close(po[1]); return r; }
    int ex[2];
    if (pipe2(ex, O_CLOEXEC) < 0) { close(po[0]); close(po[1]); close(pe[0]); close(pe[1]); return r; }
    std::vector<char *> av;
    for (auto &a : argv) av.push_back(const_cast<char *>(a.c_str()));
    av.push_back(nullptr);
    pid_t pid = fork();
    if (pid == 0) {
        int nul = open("/dev/null", O_RDONLY);
        dup2(nul, 0); dup2(po[1], 1); dup2(pe[1], 2);
        sigset_t s; sigemptyset(&s); sigprocmask(SIG_SETMASK, &s, nullptr);
        execvp(av[0], av.data());
        int e = errno;
        (void)!write(ex[1], &e, sizeof e);
        _exit(127);
    }
    close(po[1]); close(pe[1]); close(ex[1]);
    if (pid < 0) { close(po[0]); close(pe[0]); close(ex[0]); return r; }
    int e = 0;
    r.started = read(ex[0], &e, sizeof e) != (ssize_t)sizeof e;
    close(ex[0]);
    struct timespec t0; clock_gettime(CLOCK_MONOTONIC, &t0);
    struct pollfd fds[2] = {{po[0], POLLIN, 0}, {pe[0], POLLIN, 0}};
    int open_fds = 2;
    char buf[16384];
    while (open_fds > 0) {
        struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
        long left = (long)timeout_s * 1000 - ((t.tv_sec - t0.tv_sec) * 1000 + (t.tv_nsec - t0.tv_nsec) / 1000000);
        if (left <= 0) { r.timed_out = true; break; }
        int n = poll(fds, 2, (int)left);
        if (n < 0) { if (errno == EINTR) continue; break; }
        for (int i = 0; i < 2; i++) {
            if (fds[i].fd < 0 || !fds[i].revents) continue;
            ssize_t k = read(fds[i].fd, buf, sizeof buf);
            if (k > 0) (i ? r.err : r.out).append(buf, k);
            else if (k == 0 || (k < 0 && errno != EINTR && errno != EAGAIN)) { close(fds[i].fd); fds[i].fd = -1; open_fds--; }
        }
    }
    for (auto &f : fds) if (f.fd >= 0) close(f.fd);
    if (r.timed_out) kill(pid, SIGKILL);
    int st = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    r.rc = r.timed_out ? -1 : WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    if (!r.started) r.rc = -1;
    return r;
}
bool spawn_detached(const std::vector<std::string> &argv, int *exec_errno, bool quiet, const std::string &cwd) {
    if (argv.empty()) return false;
    int ex[2];
    if (pipe2(ex, O_CLOEXEC) < 0) return false;
    std::vector<char *> av;
    for (auto &a : argv) av.push_back(const_cast<char *>(a.c_str()));
    av.push_back(nullptr);
    pid_t pid = fork();
    if (pid == 0) {
        // double fork: the child is reparented, nothing to reap here
        pid_t p2 = fork();
        if (p2 != 0) _exit(p2 < 0 ? 1 : 0);
        setsid();
        if (!cwd.empty() && chdir(cwd.c_str()) != 0) {}
        int nul = open("/dev/null", O_RDWR);
        dup2(nul, 0);
        if (quiet) { dup2(nul, 1); dup2(nul, 2); }
        sigset_t s; sigemptyset(&s); sigprocmask(SIG_SETMASK, &s, nullptr);
        execvp(av[0], av.data());
        int e = errno;
        (void)!write(ex[1], &e, sizeof e);
        _exit(127);
    }
    close(ex[1]);
    if (pid < 0) { close(ex[0]); return false; }
    int st;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    int e = 0;
    ssize_t n = read(ex[0], &e, sizeof e);
    close(ex[0]);
    if (n == (ssize_t)sizeof e) { if (exec_errno) *exec_errno = e; return false; }
    return true;
}
bool which(std::string_view bin) {
    if (bin.find('/') != std::string_view::npos) return access(std::string(bin).c_str(), X_OK) == 0;
    for (auto &d : split(env("PATH", "/usr/local/bin:/usr/bin:/bin"), ':')) {
        if (d.empty()) continue;
        std::string p = d + "/" + std::string(bin);
        struct stat st;
        if (stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode) && access(p.c_str(), X_OK) == 0) return true;
    }
    return false;
}

} // namespace dsf::core
