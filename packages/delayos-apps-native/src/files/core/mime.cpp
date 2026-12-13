// 하는 일: mime.h 의 구현이에요. 처음 쓸 때 한 번 /usr/share/mime 를 읽고(작업 스레드 어디서 불러도 안전),
//          Qt 6 의 QMimeDatabase::mimeTypeForFile 순서를 그대로 따라요.
// 부르는 곳: core/info.cpp, core/apps.cpp, 화면(S2)의 폴더 목록.
#include "mime.h"
#include "util.h"

#include <algorithm>
#include <cstring>
#include <fcntl.h>
#include <fnmatch.h>
#include <map>
#include <mutex>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>

namespace dsf::core::mime {

namespace {
struct Glob { int weight; std::string type, pattern; bool cs; };
struct Rule {
    int indent = 0;
    uint32_t start = 0, range = 1;
    std::string value, mask;
    std::vector<Rule> kids;
};
struct Magic { int priority; std::string type; std::vector<Rule> rules; };

struct Db {
    std::vector<Glob> literal, other;
    std::unordered_map<std::string, std::vector<Glob>> ext;     // "*.png" -> lower-case "png"
    std::vector<Magic> magic;
    std::map<std::string, std::vector<std::string>, std::less<>> sub;
    std::map<std::string, std::string, std::less<>> alias, icons, generic;
    std::vector<std::string> dirs;                               // .../mime folders, most important first
    std::mutex comment_mu;
    std::map<std::string, std::string, std::less<>> comments;
};

void load_globs(Db &d, const std::string &file) {
    std::string data;
    if (!read_file(file, data)) return;
    for (auto &line : split(data, '\n')) {
        if (line.empty() || line[0] == '#') continue;
        auto f = split(line, ':');
        if (f.size() < 3) continue;
        Glob g{atoi(f[0].c_str()), f[1], f[2], f.size() > 3 && f[3].find("cs") != std::string::npos};
        if (g.type == "__NOGLOBS__") continue;
        if (!g.cs) g.pattern = lower_ascii(g.pattern);
        bool wild = g.pattern.find_first_of("*?[") != std::string::npos;
        if (!wild) d.literal.push_back(g);
        else if (starts(g.pattern, "*.") && g.pattern.find_first_of("*?[", 1) == std::string::npos && !g.cs) d.ext[g.pattern.substr(2)].push_back(g);
        else d.other.push_back(g);
    }
}

uint32_t num(const std::string &s, size_t &i) {
    uint32_t n = 0;
    while (i < s.size() && isdigit((unsigned char)s[i])) n = n * 10 + (s[i++] - '0');
    return n;
}
void load_magic(Db &d, const std::string &file) {
    std::string s;
    if (!read_file(file, s) || !starts(s, std::string("MIME-Magic\0\n", 12))) return;
    size_t i = 12;
    Magic *cur = nullptr;
    std::vector<Rule *> stack;
    while (i < s.size()) {
        if (s[i] == '[') {
            size_t e = s.find("]\n", i);
            if (e == std::string::npos) break;
            std::string h = s.substr(i + 1, e - i - 1);
            size_t c = h.find(':');
            d.magic.push_back({atoi(h.substr(0, c).c_str()), h.substr(c + 1), {}});
            cur = &d.magic.back();
            stack.clear();
            i = e + 2;
            continue;
        }
        Rule r;
        r.indent = isdigit((unsigned char)s[i]) ? (int)num(s, i) : 0;
        if (i >= s.size() || s[i] != '>') break;
        i++;
        r.start = num(s, i);
        if (i + 3 > s.size() || s[i] != '=') break;
        i++;
        uint32_t len = ((unsigned char)s[i] << 8) | (unsigned char)s[i + 1];
        i += 2;
        r.value = s.substr(i, len);
        i += len;
        uint32_t word = 1;
        while (i < s.size() && s[i] != '\n') {
            char c = s[i++];
            if (c == '&') { r.mask = s.substr(i, len); i += len; }
            else if (c == '~') word = num(s, i);
            else if (c == '+') r.range = num(s, i);
            else { while (i < s.size() && s[i] != '\n') i++; }
        }
        i++;
        if (word > 1 && (len % word) == 0) {             // big-endian words in the file, host order to compare
            auto swap = [&](std::string &v) { for (size_t k = 0; k + word <= v.size(); k += word) std::reverse(v.begin() + k, v.begin() + k + word); };
            swap(r.value);
            if (!r.mask.empty()) swap(r.mask);
        }
        if (!cur) continue;
        if (r.indent == 0) { cur->rules.push_back(r); stack.assign(1, &cur->rules.back()); continue; }
        while ((int)stack.size() > r.indent) stack.pop_back();
        if (stack.empty()) continue;
        stack.back()->kids.push_back(r);
        stack.push_back(&stack.back()->kids.back());
    }
}
void load_pairs(const std::string &file, std::map<std::string, std::vector<std::string>, std::less<>> &m) {
    std::string data;
    if (!read_file(file, data)) return;
    for (auto &line : split(data, '\n')) {
        size_t sp = line.find(' ');
        if (sp == std::string::npos) continue;
        m[line.substr(0, sp)].push_back(line.substr(sp + 1));
    }
}
void load_map(const std::string &file, std::map<std::string, std::string, std::less<>> &m, char sep) {
    std::string data;
    if (!read_file(file, data)) return;
    for (auto &line : split(data, '\n')) {
        size_t sp = line.find(sep);
        if (sp == std::string::npos) continue;
        m.emplace(line.substr(0, sp), line.substr(sp + 1));
    }
}

Db &db() {
    static Db d;
    static std::once_flag once;
    std::call_once(once, [] {
        std::vector<std::string> dirs{xdg("XDG_DATA_HOME", ".local/share") + "/mime"};
        for (auto &x : split(env("XDG_DATA_DIRS", "/usr/local/share:/usr/share"), ':')) if (!x.empty()) dirs.push_back(x + "/mime");
        // the lowest-priority folder first, so that the user's own types are added last (and win ties)
        for (auto it = dirs.rbegin(); it != dirs.rend(); ++it) {
            if (!exists(*it + "/globs2") && !exists(*it + "/magic")) continue;
            load_globs(d, *it + "/globs2");
            load_magic(d, *it + "/magic");
            load_pairs(*it + "/subclasses", d.sub);
            load_map(*it + "/aliases", d.alias, ' ');
            load_map(*it + "/icons", d.icons, ':');
            load_map(*it + "/generic-icons", d.generic, ':');
        }
        d.dirs = dirs;
        std::stable_sort(d.magic.begin(), d.magic.end(), [](const Magic &a, const Magic &b) { return a.priority > b.priority; });
    });
    return d;
}

struct GlobResult {
    int weight = 0; size_t len = 0;
    std::vector<std::string> best, all;
    void add(const std::string &type, int w, const std::string &pattern) {
        if (std::find(all.begin(), all.end(), type) != all.end()) return;
        if (w < weight) { all.push_back(type); return; }
        bool replace = w > weight;
        if (!replace) {
            if (pattern.size() < len) return;
            if (pattern.size() > len) replace = true;
        }
        if (replace) { best.clear(); len = pattern.size(); weight = w; }
        if (std::find(best.begin(), best.end(), type) == best.end()) best.push_back(type);
        all.push_back(type);
    }
};

// pass 0: only the case-sensitive patterns, against the name as written; pass 1: the others, lower-cased.
// Qt drops the case-insensitive matches when a case-sensitive pattern matched ("*.c:cs" beats "*.C").
GlobResult by_name_pass(const std::string &name, const std::string &low, bool cs_pass) {
    Db &d = db();
    GlobResult r;
    for (auto &g : d.literal) if (g.cs == cs_pass && (g.cs ? name : low) == g.pattern) r.add(g.type, g.weight, g.pattern);
    // "*.tar.gz" and "*.gz" are both fast patterns: try every suffix after a dot
    if (!cs_pass)
        for (size_t p = low.find('.'); p != std::string::npos; p = low.find('.', p + 1)) {
            auto it = d.ext.find(low.substr(p + 1));
            if (it != d.ext.end()) for (auto &g : it->second) r.add(g.type, g.weight, g.pattern);
        }
    for (auto &g : d.other)
        if (g.cs == cs_pass && fnmatch(g.pattern.c_str(), (g.cs ? name : low).c_str(), 0) == 0) r.add(g.type, g.weight, g.pattern);
    return r;
}

GlobResult by_name(std::string_view filename0) {
    std::string name(filename0), low = lower_ascii(name);
    GlobResult r = by_name_pass(name, low, true);
    if (!r.all.empty()) return r;
    return by_name_pass(name, low, false);
}

bool rule_match(const Rule &r, const std::string &data) {
    size_t len = r.value.size();
    for (uint32_t off = r.start; off < r.start + r.range && off + len <= data.size(); off++) {
        bool ok = true;
        for (size_t k = 0; k < len && ok; k++) {
            unsigned char m = r.mask.empty() ? 0xff : (unsigned char)r.mask[k];
            ok = ((unsigned char)data[off + k] & m) == ((unsigned char)r.value[k] & m);
        }
        if (!ok) continue;
        if (r.kids.empty()) return true;
        for (auto &k : r.kids) if (rule_match(k, data)) return true;
    }
    return false;
}

bool text_data(const std::string &data) {
    if (starts(data, "\xFE\xFF") || starts(data, "\xFF\xFE")) return true;
    for (size_t i = 0; i < data.size() && i < 128; i++) {
        unsigned char c = data[i];
        if (c < 32 && c != 9 && c != 10 && c != 13) return false;
    }
    return true;
}

std::string by_data(const std::string &data, int &accuracy) {
    accuracy = 0;
    if (data.empty()) { accuracy = 100; return "application/x-zerosize"; }
    for (auto &m : db().magic)
        for (auto &r : m.rules)
            if (rule_match(r, data)) { accuracy = m.priority; return m.type; }
    if (text_data(data)) { accuracy = 5; return "text/plain"; }
    return "application/octet-stream";
}
} // namespace

std::string canonical(std::string_view type) {
    auto &a = db().alias;
    auto it = a.find(type);
    return it == a.end() ? std::string(type) : it->second;
}

std::vector<std::string> parents(std::string_view type0) {
    std::string type = canonical(type0);
    auto &s = db().sub;
    auto it = s.find(type);
    std::vector<std::string> out;
    if (it != s.end()) for (auto &p : it->second) out.push_back(canonical(p));
    // Qt: every text/* type also inherits text/plain, even when it lists other parents
    if (starts(type, "text/") && type != "text/plain" && std::find(out.begin(), out.end(), "text/plain") == out.end())
        out.push_back("text/plain");
    if (it == s.end() || it->second.empty()) {
        if (type != "application/octet-stream" && !starts(type, "inode/") && !starts(type, "all/") && !starts(type, "x-content/"))
            out.push_back("application/octet-stream");
    }
    return out;
}

bool inherits(std::string_view type, std::string_view base) {
    std::string t = canonical(type), b = canonical(base);
    if (t == b) return true;
    std::vector<std::string> todo{t};
    for (size_t i = 0; i < todo.size() && i < 64; i++)
        for (auto &p : parents(todo[i])) {
            if (p == b) return true;
            if (std::find(todo.begin(), todo.end(), p) == todo.end()) todo.push_back(p);
        }
    return false;
}

std::string for_name(std::string_view filename) {
    GlobResult r = by_name(filename);
    if (r.best.empty()) return "application/octet-stream";
    if (r.best.size() > 1) std::sort(r.best.begin(), r.best.end());
    return canonical(r.best[0]);
}

std::string for_file(const std::string &path) {
    struct stat st;
    if (stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) return "inode/directory";
    GlobResult r = by_name(basename(path));
    if (r.all.size() == 1) return canonical(r.best.empty() ? r.all[0] : r.best[0]);
    std::string data;
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    bool opened = fd >= 0;
    if (opened) {
        data.resize(16384);
        ssize_t n = (S_ISREG(st.st_mode)) ? read(fd, data.data(), data.size()) : -1;
        data.resize(n > 0 ? n : 0);
        close(fd);
        if (n < 0) opened = false;
    }
    if (opened) {
        int acc = 0;
        std::string sniffed = by_data(data, acc);
        if (acc > 0) {
            if (std::find(r.best.begin(), r.best.end(), sniffed) != r.best.end()) return canonical(sniffed);
            for (auto &m : r.all) if (inherits(m, sniffed)) return canonical(m);
            if (r.all.empty()) return canonical(sniffed);
        }
    }
    if (r.all.size() > 1) {
        std::sort(r.best.begin(), r.best.end());
        if (!r.best.empty()) return canonical(r.best[0]);
    }
    return "application/octet-stream";
}

std::string icon_name(std::string_view type) {
    auto &m = db().icons;
    auto it = m.find(type);
    if (it != m.end()) return it->second;
    std::string s(type);
    std::replace(s.begin(), s.end(), '/', '-');
    return s;
}
std::string generic_icon_name(std::string_view type) {
    auto &m = db().generic;
    auto it = m.find(type);
    if (it != m.end()) return it->second;
    std::string s(type);
    size_t p = s.find('/');
    return (p == std::string::npos ? s : s.substr(0, p)) + "-x-generic";
}

// <comment xml:lang="ko">…</comment> in <dir>/<media>/<sub>.xml, in the UI language (Qt: QLocale().uiLanguages())
std::string comment(std::string_view type0) {
    std::string type = canonical(type0);
    Db &d = db();
    {
        std::lock_guard<std::mutex> g(d.comment_mu);
        auto it = d.comments.find(type);
        if (it != d.comments.end()) return it->second;
    }
    std::string code = locale_code();
    std::vector<std::string> langs;
    if (code.find('_') != std::string::npos) langs.push_back(code);
    langs.push_back(lower_ascii(split(code, '_')[0]));
    std::string best, plain;
    size_t best_rank = langs.size();
    for (auto &dir : d.dirs) {
        std::string x;
        if (!read_file(dir + "/" + type + ".xml", x)) continue;
        for (size_t p = x.find("<comment"); p != std::string::npos; p = x.find("<comment", p + 1)) {
            size_t gt = x.find('>', p), end = x.find("</comment>", p);
            if (gt == std::string::npos || end == std::string::npos || gt > end) continue;
            std::string attrs = x.substr(p + 8, gt - p - 8), text = x.substr(gt + 1, end - gt - 1);
            // the few XML entities a comment uses
            for (auto [e, c] : {std::pair{"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}}) {
                size_t q;
                while ((q = text.find(e)) != std::string::npos) text.replace(q, strlen(e), c);
            }
            size_t l = attrs.find("xml:lang=\"");
            if (l == std::string::npos) { if (plain.empty()) plain = text; continue; }
            std::string lang = attrs.substr(l + 10, attrs.find('"', l + 10) - l - 10);
            for (size_t k = 0; k < best_rank; k++) if (lang == langs[k]) { best = text; best_rank = k; break; }
        }
        if (!plain.empty() || !best.empty()) break;
    }
    std::string out = !best.empty() ? best : plain;
    std::lock_guard<std::mutex> g(d.comment_mu);
    d.comments.emplace(type, out);
    return out;
}

std::string kind_of(const std::string &path, bool is_dir, std::string_view type) {
    if (is_dir) return tr("폴더");
    std::string t = type.empty() ? for_name(basename(path)) : std::string(type);
    std::string c = comment(t);
    return c.empty() ? t : c;
}
std::string icon_of(const std::string &path, bool is_dir, std::string_view type) {
    if (is_dir) return "folder";
    std::string t = type.empty() ? for_name(basename(path)) : std::string(type);
    std::string i = icon_name(t);
    if (i.empty()) i = generic_icon_name(t);
    return i.empty() ? "text-x-generic" : i;
}

} // namespace dsf::core::mime
