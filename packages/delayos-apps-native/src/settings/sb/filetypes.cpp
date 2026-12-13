// 하는 일: 파일 형식(MIME)별 기본 앱을 읽고 바꿔요. 형식마다 열 수 있는 앱 목록, 지금 기본 앱, 확장자로 형식 찾기.
// 부르는 곳: 설정 앱 FileTypes.qml 이 "sb.filetypes.<함수>" 로 불러요.
#include "filetypes.h"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <mutex>
#include <optional>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>
#include <unordered_set>

// Default apps per file type: ~/.config/mimeapps.list [Default Applications] (+ [Added Associations]), the same file
// and keys KDE's file association window writes. Handlers come from every .desktop file's MimeType= (aliases folded),
// descriptions from /usr/share/mime/<type>.xml, extensions from globs2. Built once and kept while the application
// dirs and the mime database are unchanged (one stat each).
namespace ds::settings::sb::filetypes {

static const std::string MIME_DIR = "/usr/share/mime";

// shown first: (group, mime)
static const std::pair<const char *, const char *> COMMON[] = {
    {"photo", "image/jpeg"}, {"photo", "image/png"}, {"photo", "image/webp"}, {"photo", "image/gif"},
    {"video", "video/mp4"}, {"video", "video/x-matroska"}, {"video", "video/webm"},
    {"music", "audio/mpeg"}, {"music", "audio/flac"}, {"music", "audio/ogg"},
    {"doc", "application/pdf"}, {"doc", "application/vnd.openxmlformats-officedocument.wordprocessingml.document"},
    {"doc", "text/plain"},
    {"archive", "application/zip"}, {"archive", "application/x-7z-compressed"},
    {"web", "text/html"},
};

// ---- small helpers
static bool mime_part(std::string_view s) {
    if (s.empty() || !isalnum((unsigned char)s[0])) return false;
    for (char c : s)
        if (!isalnum((unsigned char)c) && !strchr("!#$&^_.+-", c)) return false;
    return true;
}
// ^[A-Za-z0-9][A-Za-z0-9!#$&^_.+-]*/[A-Za-z0-9][A-Za-z0-9!#$&^_.+-]*$
static bool mime_ok(std::string_view m) {
    size_t sl = m.find('/');
    return sl != std::string_view::npos && mime_part(m.substr(0, sl)) && mime_part(m.substr(sl + 1));
}
// ^[A-Za-z0-9._+-]+\.desktop$
static bool id_ok(std::string_view s) {
    if (s.size() < 9 || !ends(s, ".desktop")) return false;
    for (char c : s)
        if (!isalnum((unsigned char)c) && !strchr("._+-", c)) return false;
    return true;
}
static bool py_int(std::string_view s0, long long &v) {   // Python int(str)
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
// Python str.lower() for Latin-1/Extended-A, Greek and Cyrillic; the rest as is
static std::string u8lower(std::string_view s) {
    std::string o;
    o.reserve(s.size());
    for (size_t k = 0; k < s.size();) {
        unsigned char c = s[k];
        if (c < 0x80) { o += (char)(c >= 'A' && c <= 'Z' ? c + 32 : c); k++; continue; }
        if ((c >> 5) != 6 || k + 1 >= s.size()) { o += (char)c; k++; continue; }
        uint32_t cp = (c & 31) << 6 | (s[k + 1] & 63);
        if ((cp >= 0xC0 && cp <= 0xDE && cp != 0xD7) || (cp >= 0x391 && cp <= 0x3AB && cp != 0x3A2) || (cp >= 0x410 && cp <= 0x42F)) cp += 0x20;
        else if (cp >= 0x400 && cp <= 0x40F) cp += 0x50;
        else if (cp >= 0x100 && cp <= 0x17F && cp != 0x130 && cp != 0x138 && cp != 0x149 && cp != 0x178 && cp != 0x17F) {
            bool odd_upper = (cp >= 0x139 && cp <= 0x148) || (cp >= 0x179 && cp <= 0x17E);
            if (odd_upper ? (cp & 1) : !(cp & 1)) cp += 1;
        }
        o += (char)(0xC0 | cp >> 6);
        o += (char)(0x80 | (cp & 63));
        k += 2;
    }
    return o;
}
static size_t u8len(std::string_view s) {
    size_t n = 0;
    for (unsigned char c : s) if ((c & 0xC0) != 0x80) n++;
    return n;
}
static std::vector<std::string> read_lines(const std::string &path) {
    std::string d;
    if (!read_file(path, d)) return {};
    return lines(d);
}
static std::string pjoin(const std::string &d, const std::string &f) {   // os.path.join
    if (d.empty()) return f;
    return ends(d, "/") ? d + f : d + "/" + f;
}
template <class V> static bool has(const std::vector<V> &v, const V &x) { return std::find(v.begin(), v.end(), x) != v.end(); }

// ---- the database
struct App { std::string n, i; long long p = 0; bool h = false; };
struct Info { std::string d; std::vector<std::string> e; std::string ic; };
struct Db {
    std::unordered_map<std::string, App> apps;
    std::vector<std::string> horder;                                       // handlers in insertion order
    std::unordered_map<std::string, std::vector<std::string>> handlers;
    std::unordered_map<std::string, Info> info;
    std::unordered_map<std::string, std::string> aliases;
    std::unordered_map<std::string, std::pair<long long, std::string>> by_ext;
    std::string al(const std::string &m) const { auto it = aliases.find(m); return it == aliases.end() ? m : it->second; }
    const std::vector<std::string> &hs(const std::string &m) const {
        static const std::vector<std::string> none;
        auto it = handlers.find(m);
        return it == handlers.end() ? none : it->second;
    }
};

static const std::string &lc() { static const std::string c = locale_code(); return c; }

static std::vector<int64_t> stamp() {
    std::vector<int64_t> k;
    std::vector<std::string> ds = desktop_dirs();
    ds.push_back(MIME_DIR);
    for (auto &d : ds) {
        struct stat st;
        k.push_back(stat(d.c_str(), &st) == 0 ? (int64_t)st.st_mtim.tv_sec * 1000000000LL + st.st_mtim.tv_nsec : 0);
    }
    return k;
}

static std::unordered_map<std::string, std::string> read_aliases() {
    std::unordered_map<std::string, std::string> al;
    for (auto &l : read_lines(MIME_DIR + "/aliases")) {
        auto p = split_ws(l);
        if (p.size() == 2) al[p[0]] = p[1];
    }
    return al;
}

// mime -> ["jpg", "jpeg"] and ext -> (weight, mime), from globs2 ("weight:mime:glob")
static void read_globs(std::unordered_map<std::string, std::vector<std::string>> &by_mime,
                       std::unordered_map<std::string, std::pair<long long, std::string>> &by_ext) {
    for (auto &l : read_lines(MIME_DIR + "/globs2")) {
        if (l.empty() || l[0] == '#') continue;
        auto p = split(l, ':');
        if (p.size() < 3) continue;
        long long w;
        if (!py_int(p[0], w)) w = 50;
        const std::string &mime = p[1], &g = p[2];
        if (!starts(g, "*.") || g.find_first_of("*?[", 2) != std::string::npos) continue;
        std::string ext = u8lower(std::string_view(g).substr(2));
        auto &lst = by_mime[mime];
        if (!has(lst, ext)) lst.push_back(ext);
        auto it = by_ext.find(ext);
        if (it == by_ext.end() || w > it->second.first) by_ext[ext] = {w, mime};
    }
}

static bool ws(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }

// (description, icon) from /usr/share/mime/<type>.xml
static std::pair<std::string, std::string> mime_info(const std::string &mime) {
    std::string txt;
    if (!read_file(MIME_DIR + "/" + mime + ".xml", txt)) return {"", ""};
    const size_t N = txt.size();
    // <comment(?:\s+xml:lang="([^"]+)")?\s*>([^<]*)</comment>
    auto tail = [&](size_t k, std::string &t, size_t &e) {
        while (k < N && ws(txt[k])) k++;
        if (k >= N || txt[k] != '>') return false;
        size_t s = ++k;
        while (k < N && txt[k] != '<') k++;
        if (txt.compare(k, 10, "</comment>") != 0) return false;
        t = txt.substr(s, k - s);
        e = k + 10;
        return true;
    };
    std::vector<std::string> want;
    if (!starts(lc(), "en")) want = {lc(), split(lc(), '_')[0]};
    std::vector<std::pair<std::string, std::string>> found;
    std::string plain;
    bool have_plain = false;
    for (size_t p = 0; (p = txt.find("<comment", p)) != std::string::npos;) {
        size_t q = p + 8, endp = 0, k = q;
        std::string lang, text;
        bool m = false;
        if (k < N && ws(txt[k])) {
            while (k < N && ws(txt[k])) k++;
            if (txt.compare(k, 10, "xml:lang=\"") == 0) {
                k += 10;
                size_t s = k;
                while (k < N && txt[k] != '"') k++;
                if (k < N && k > s) {
                    lang = txt.substr(s, k - s);
                    m = tail(k + 1, text, endp);
                }
            }
        }
        if (!m) { lang.clear(); m = tail(q, text, endp); }
        if (!m) { p++; continue; }
        if (lang.empty()) { if (!have_plain || plain.empty()) { plain = text; have_plain = true; } }
        else {
            bool in = false;
            for (auto &f : found) if (f.first == lang) in = true;
            if (!in) found.emplace_back(lang, text);
        }
        p = endp;
    }
    std::string desc = plain;
    for (auto &w : want) {
        bool hit = false;
        for (auto &f : found) if (f.first == w) { desc = f.second; hit = true; break; }
        if (hit) break;
    }
    // <icon\s+name="([^"]+)" first, else <generic-icon\s+name="..."
    auto icon = [&](const char *tag) -> std::string {
        size_t tl = strlen(tag);
        for (size_t p = 0; (p = txt.find(tag, p)) != std::string::npos; p++) {
            size_t k = p + tl;
            if (k >= N || !ws(txt[k])) continue;
            while (k < N && ws(txt[k])) k++;
            if (txt.compare(k, 6, "name=\"") != 0) continue;
            k += 6;
            size_t s = k;
            while (k < N && txt[k] != '"') k++;
            if (k < N && k > s) return txt.substr(s, k - s);
        }
        return "";
    };
    std::string ic = icon("<icon");
    if (ic.empty()) ic = icon("<generic-icon");
    return {strip(desc), ic};
}

// names in the Breeze mimetypes icons, to fall back to a generic icon for a type it lacks
static std::optional<std::unordered_set<std::string>> icon_names() {
    for (const char *d : {"/usr/share/icons/breeze/mimetypes/32", "/usr/share/icons/breeze/mimetypes/64"}) {
        if (!is_dir(d)) continue;
        std::unordered_set<std::string> s;
        for (auto &n : list_dir(d)) {
            size_t dot = n.rfind('.');
            s.insert(dot == std::string::npos ? n : n.substr(0, dot));
        }
        return s;
    }
    return std::nullopt;
}

static std::shared_ptr<const Db> build() {
    auto db = std::make_shared<Db>();
    db->aliases = read_aliases();
    std::unordered_set<std::string> seen;
    for (auto &d : desktop_dirs()) {
        for (auto &fn : list_dir(d)) {
            if (!ends(fn, ".desktop") || seen.count(fn)) continue;
            seen.insert(fn);   // the first dir wins (user files over system ones)
            Entry e;
            if (!parse_desktop(pjoin(d, fn), e) || e.empty() || eget(e, "Type", "Application") != "Application" ||
                eget(e, "Hidden") == "true")
                continue;
            std::string mt = eget(e, "MimeType");
            std::string ps = eget(e, "InitialPreference");
            if (ps.empty()) ps = eget(e, "X-KDE-InitialPreference");
            long long pref = 0;
            if (!ps.empty() && !py_int(ps, pref)) pref = 0;
            std::string n = name_of(e);
            db->apps[fn] = {n.empty() ? fn.substr(0, fn.size() - 8) : n, eget(e, "Icon"), pref, eget(e, "NoDisplay") == "true"};
            for (auto &m0 : split(mt, ';')) {
                std::string m = db->al(strip(m0));
                if (m.empty() || starts(m, "x-scheme-handler/") || !mime_ok(m)) continue;
                auto it = db->handlers.find(m);
                if (it == db->handlers.end()) { db->horder.push_back(m); db->handlers[m] = {fn}; }
                else if (!has(it->second, fn)) it->second.push_back(fn);
            }
        }
    }
    std::unordered_map<std::string, std::vector<std::string>> exts;
    read_globs(exts, db->by_ext);
    auto icons = icon_names();
    std::unordered_set<std::string> ms(db->horder.begin(), db->horder.end());
    for (auto &c : COMMON) ms.insert(db->al(c.second));
    for (auto &m : ms) {
        auto [desc, ic] = mime_info(m);
        std::string name = replace_all(m, "/", "-");
        if (icons) {
            std::string gen = split(m, '/')[0] + "-x-generic";
            std::string pick = "unknown";
            for (auto *x : {&ic, &name, &gen})
                if (!x->empty() && icons->count(*x)) { pick = *x; break; }
            ic = pick;
        } else if (ic.empty()) {
            ic = name;
        }
        std::vector<std::string> e;
        if (auto it = exts.find(m); it != exts.end()) e.assign(it->second.begin(), it->second.begin() + std::min<size_t>(6, it->second.size()));
        db->info[m] = {desc.empty() ? m : desc, e, ic};
    }
    return db;
}

static std::shared_ptr<const Db> get_db() {
    static std::mutex mu;
    static std::vector<int64_t> key;
    static std::shared_ptr<const Db> cached;
    auto k = stamp();
    std::lock_guard<std::mutex> g(mu);
    if (!cached || key != k) {   // a new Db: a caller still reading the old one keeps it
        cached = build();
        key = k;
    }
    return cached;
}

// ---- mimeapps.list
using Keys = std::vector<std::pair<std::string, std::vector<std::string>>>;
using Groups = std::vector<std::pair<std::string, Keys>>;

static const Keys *gget(const Groups &gs, std::string_view name) {
    for (auto &g : gs) if (g.first == name) return &g.second;
    return nullptr;
}
static const std::vector<std::string> *kget(const Keys *ks, std::string_view key) {
    if (ks) for (auto &k : *ks) if (k.first == key) return &k.second;
    return nullptr;
}

static Groups parse_groups(const std::string &path) {
    Groups res;
    std::string g;
    size_t gi = 0;
    for (auto &l : read_lines(path)) {
        std::string s = strip(l);
        if (starts(s, "[") && ends(s, "]")) {
            g = s.size() >= 2 ? s.substr(1, s.size() - 2) : "";
            gi = res.size();
            for (size_t k = 0; k < res.size(); k++) if (res[k].first == g) gi = k;
            if (gi == res.size()) res.emplace_back(g, Keys{});
        } else if (!g.empty() && contains(s, "=") && !starts(s, "#")) {
            size_t eq = s.find('=');
            std::string k = strip(std::string_view(s).substr(0, eq));
            auto v = split(strip(std::string_view(s).substr(eq + 1)), ';', true);
            bool set = false;
            for (auto &kv : res[gi].second) if (kv.first == k) { kv.second = v; set = true; }
            if (!set) res[gi].second.emplace_back(k, v);
        }
    }
    return res;
}

// XDG precedence: config home, config dirs, data home, data dirs; desktop-specific (kde-) before plain
static std::vector<std::string> desks() {
    const char *x = getenv("XDG_CURRENT_DESKTOP");
    std::vector<std::string> o;
    for (auto &d : split(x ? x : "KDE", ':')) if (!d.empty()) o.push_back(lower(d));
    return o;
}
static std::vector<std::string> mimeapps_files() {
    auto desk = desks();
    std::vector<std::string> files;
    auto pair = [&](const std::string &d) {
        for (auto &x : desk) files.push_back(pjoin(d, x + "-mimeapps.list"));
        files.push_back(pjoin(d, "mimeapps.list"));
    };
    pair(config_home());
    for (auto &d : split(env("XDG_CONFIG_DIRS", "/etc/xdg"), ':')) pair(d);
    pair(pjoin(data_home(), "applications"));
    for (auto &d : split(env("XDG_DATA_DIRS", "/usr/local/share:/usr/share"), ':')) pair(pjoin(d, "applications"));
    return files;
}

struct Defs {
    std::unordered_map<std::string, std::string> defs;
    std::unordered_map<std::string, std::vector<std::string>> added;
    std::unordered_map<std::string, std::unordered_set<std::string>> removed;
    bool rem(const std::string &m, const std::string &i) const {
        auto it = removed.find(m);
        return it != removed.end() && it->second.count(i);
    }
    const std::vector<std::string> &add(const std::string &m) const {
        static const std::vector<std::string> none;
        auto it = added.find(m);
        return it == added.end() ? none : it->second;
    }
};

// mime -> current default id (the first file that names an installed one), else the first added association,
// else the handler with the highest InitialPreference (what KDE's KService picks)
static Defs defaults(const Db &db) {
    Defs D;
    for (auto &f : mimeapps_files()) {
        Groups gs = parse_groups(f);
        if (auto *ks = gget(gs, "Removed Associations"))
            for (auto &[m, ids] : *ks) D.removed[db.al(m)].insert(ids.begin(), ids.end());
        if (auto *ks = gget(gs, "Default Applications"))
            for (auto &[m0, ids] : *ks) {
                std::string m = db.al(m0);
                if (D.defs.count(m)) continue;
                for (auto &i : ids)
                    if (db.apps.count(i) && !D.rem(m, i)) { D.defs[m] = i; break; }
            }
        if (auto *ks = gget(gs, "Added Associations"))
            for (auto &[m0, ids] : *ks) {
                std::string m = db.al(m0);
                for (auto &i : ids)
                    if (db.apps.count(i) && !D.rem(m, i)) {
                        auto &v = D.added[m];
                        if (!has(v, i)) v.push_back(i);
                    }
            }
    }
    return D;
}

static std::vector<std::string> handlers_of(const Db &db, const Defs &D, const std::string &m) {
    std::vector<std::string> lst = D.add(m), o;
    for (auto &i : db.hs(m)) if (!has(D.add(m), i)) lst.push_back(i);
    for (auto &i : lst) if (!D.rem(m, i)) o.push_back(i);
    return o;
}

static std::string current(const Db &db, const Defs &D, const std::string &m) {
    if (auto it = D.defs.find(m); it != D.defs.end()) return it->second;
    if (!D.add(m).empty()) return D.add(m)[0];
    std::string best;
    long long bp = 0;
    for (auto &i : db.hs(m)) {
        if (D.rem(m, i)) continue;
        long long p = db.apps.at(i).p;
        if (best.empty() || p > bp) { best = i; bp = p; }
    }
    return best;
}

static Json item(const Db &db, const std::string &m, const Defs &D, const std::string &group = "") {
    Info inf{m, {}, "unknown"};
    if (auto it = db.info.find(m); it != db.info.end()) inf = it->second;
    auto all = handlers_of(db, D, m);
    std::string cur = current(db, D, m);
    std::vector<std::string> hs;
    for (auto &i : all) if (!db.apps.at(i).h) hs.push_back(i);   // NoDisplay helpers only when they are the default
    if (!cur.empty() && !has(hs, cur)) hs.insert(hs.begin(), cur);
    return Json::obj({{"m", m}, {"d", inf.d}, {"e", Json::strs(inf.e)}, {"ic", inf.ic}, {"g", group}, {"a", Json::strs(hs)},
                      {"def", cur}});
}

static Json names_of(const Db &db, const std::vector<std::string> &ids) {
    Json o = Json::obj();
    for (auto &i : ids)
        if (auto it = db.apps.find(i); it != db.apps.end() && !o.has(i))
            o.set(i, Json::obj({{"n", it->second.n}, {"i", it->second.i}}));
    return o;
}

Json list_types() {
    auto dbp = get_db();
    const Db &db = *dbp;
    Defs D = defaults(db);
    Json common = Json::arr();
    std::unordered_set<std::string> cm;
    for (auto &c : COMMON) {
        std::string m = db.al(c.second);
        common.push(item(db, m, D, c.first));
        cm.insert(m);
    }
    std::vector<std::pair<std::string, Json>> allt;   // (lowered description, item)
    for (auto &m : db.horder) {
        if (cm.count(m)) continue;
        Json x = item(db, m, D);
        if (x["a"].size()) allt.emplace_back(u8lower(x["d"].s()), std::move(x));
    }
    std::sort(allt.begin(), allt.end(), [](auto &a, auto &b) {
        if (a.first != b.first) return a.first < b.first;
        return a.second["m"].s() < b.second["m"].s();
    });
    Json all = Json::arr();
    std::vector<std::string> used;
    for (auto &x : common.items()) for (auto &i : x["a"].items()) used.push_back(i.s());
    for (auto &x : allt) {
        for (auto &i : x.second["a"].items()) used.push_back(i.s());
        all.push(std::move(x.second));
    }
    return Json::obj({{"common", common}, {"all", all}, {"apps", names_of(db, used)}});
}

// Python mimetypes.guess_type("x.<ext>", strict=False) without its built-in table: the system's mime.types files
static std::string guess_type(const std::string &ext) {
    static const std::pair<const char *, const char *> suffix_map[] = {{".svgz", ".svg.gz"}, {".tgz", ".tar.gz"},
        {".taz", ".tar.gz"}, {".tz", ".tar.gz"}, {".tbz2", ".tar.bz2"}, {".txz", ".tar.xz"}};
    static const char *encodings[] = {".gz", ".Z", ".bz2", ".xz", ".br"};
    static const std::pair<const char *, const char *> common_types[] = {{".rtf", "application/rtf"}, {".midi", "audio/midi"},
        {".mid", "audio/midi"}, {".jpg", "image/jpg"}, {".pict", "image/pict"}, {".pct", "image/pict"}, {".pic", "image/pict"},
        {".webp", "image/webp"}, {".xul", "text/xul"}};
    static const std::unordered_map<std::string, std::string> types = [] {
        std::unordered_map<std::string, std::string> t;
        for (const char *f : {"/etc/mime.types", "/etc/httpd/mime.types", "/etc/httpd/conf/mime.types", "/etc/apache/mime.types",
                              "/etc/apache2/mime.types", "/usr/local/etc/httpd/conf/mime.types", "/usr/local/lib/netscape/mime.types",
                              "/usr/local/etc/httpd/conf/mime.types", "/usr/local/etc/mime.types"})
            for (auto &l : read_lines(f)) {
                auto w = split_ws(l);
                for (size_t k = 0; k < w.size(); k++)
                    if (w[k][0] == '#') { w.resize(k); break; }
                for (size_t k = 1; k < w.size(); k++) t["." + w[k]] = w[0];
            }
        return t;
    }();
    auto splitext = [](const std::string &p, std::string &base, std::string &e) {
        size_t dot = p.rfind('.');
        size_t start = 0;
        while (start < p.size() && p[start] == '.') start++;
        if (dot == std::string::npos || dot < start) { base = p; e.clear(); return; }
        base = p.substr(0, dot);
        e = p.substr(dot);
    };
    std::string base, e;
    splitext("x." + ext, base, e);
    for (bool again = true; again;) {
        again = false;
        for (auto &[k, v] : suffix_map)
            if (lower(e) == k) { splitext(base + v, base, e); again = true; break; }
    }
    for (auto *x : encodings)
        if (e == x) { splitext(base, base, e); break; }
    for (const std::string &k : {e, lower(e)})
        if (auto it = types.find(k); it != types.end()) return it->second;
    for (const std::string &k : {e, lower(e)})
        for (auto &[x, t] : common_types) if (k == x) return t;
    return "";
}

Json by_ext(const std::string &ext0) {
    std::string ext = strip(ext0);
    ext.erase(0, ext.find_first_not_of('*') == std::string::npos ? ext.size() : ext.find_first_not_of('*'));
    ext.erase(0, ext.find_first_not_of('.') == std::string::npos ? ext.size() : ext.find_first_not_of('.'));
    ext = u8lower(ext);
    if (ext.empty() || u8len(ext) > 32 || contains(ext, "/")) return Json::obj();
    auto dbp = get_db();
    const Db &db = *dbp;
    std::string m;
    if (auto it = db.by_ext.find(ext); it != db.by_ext.end()) m = it->second.second;
    if (m.empty()) m = guess_type(ext);
    if (m.empty()) return Json::obj();
    m = db.al(m);
    Defs D = defaults(db);
    Json it = item(db, m, D);
    if (!db.info.count(m)) {
        auto [desc, ic] = mime_info(m);
        it.set("d", desc.empty() ? m : desc);
    }
    std::vector<std::string> ids;
    for (auto &i : it["a"].items()) ids.push_back(i.s());
    it.set("names", names_of(db, ids));
    return it;
}

// changes: key -> value (nullopt removes the key); the rest of the file is kept as it is
using Changes = std::vector<std::pair<std::string, std::optional<std::string>>>;
static bool set_keys(const std::string &path, const std::string &group, const Changes &changes) {
    std::vector<std::string> out;
    std::unordered_set<std::string> done;
    bool in_any = false, started = false;
    std::string g;
    auto pending = [&] {
        for (auto &[k, v] : changes)
            if (!done.count(k) && v) { out.push_back(k + "=" + *v); done.insert(k); }
    };
    for (auto &l : read_lines(path)) {
        std::string s = strip(l);
        if (starts(s, "[") && ends(s, "]")) {
            if (in_any && g == group) pending();   // keys the group did not have yet
            g = s.size() >= 2 ? s.substr(1, s.size() - 2) : "";
            in_any = true;
            if (g == group) started = true;
            out.push_back(l);
            continue;
        }
        if (in_any && g == group && contains(s, "=") && !starts(s, "#")) {
            std::string k = strip(std::string_view(s).substr(0, s.find('=')));
            auto c = std::find_if(changes.begin(), changes.end(), [&](auto &x) { return x.first == k; });
            if (c != changes.end()) {
                if (!done.count(k) && c->second) out.push_back(k + "=" + *c->second);
                done.insert(k);
                continue;
            }
        }
        out.push_back(l);
    }
    if (in_any && g == group) pending();
    bool any = std::any_of(changes.begin(), changes.end(), [](auto &x) { return x.second.has_value(); });
    if (!started && any) {
        while (!out.empty() && strip(out.back()).empty()) out.pop_back();
        if (!out.empty()) out.push_back("");
        out.push_back("[" + group + "]");
        for (auto &[k, v] : changes) if (v) out.push_back(k + "=" + *v);
    }
    // a group left empty is kept: KDE does the same
    if (!mkdirs(dirname(path))) return false;
    std::string data = join(out, "\n") + "\n", tmp = path + ".delay-tmp";
    int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    if (fd < 0) return false;
    size_t off = 0;
    while (off < data.size()) {
        ssize_t n = write(fd, data.data() + off, data.size() - off);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { close(fd); return false; }
        off += n;
    }
    if (close(fd) != 0) return false;
    return rename(tmp.c_str(), path.c_str()) == 0;
}

// [Default Applications] mime=<id>; and <id> first in [Added Associations] (as KDE writes it). A desktop-specific
// user file (kde-mimeapps.list) that names the type would win, so the key goes there too.
Json set_default(const std::string &mime0, const std::string &app_id) {
    if (!mime_ok(mime0) || !id_ok(app_id)) return Json::obj({{"ok", false}, {"error", "invalid"}});
    auto dbp = get_db();
    const Db &db = *dbp;
    std::string mime = db.al(mime0);
    if (!db.apps.count(app_id)) return Json::obj({{"ok", false}, {"error", "unknown"}});
    std::string home = config_home(), path = pjoin(home, "mimeapps.list");
    Json werr = Json::obj({{"ok", false}, {"error", "write"}});
    Groups gs = parse_groups(path);
    std::vector<std::string> add{app_id};
    if (auto *v = kget(gget(gs, "Added Associations"), mime))
        for (auto &i : *v) if (i != app_id) add.push_back(i);
    if (!set_keys(path, "Added Associations", {{mime, join(add, ";") + ";"}})) return werr;
    if (!set_keys(path, "Default Applications", {{mime, app_id}})) return werr;
    if (auto *rem = kget(gget(gs, "Removed Associations"), mime); rem && !rem->empty() && has(*rem, app_id)) {
        std::vector<std::string> left;
        for (auto &i : *rem) if (i != app_id) left.push_back(i);
        std::optional<std::string> v;
        if (!left.empty()) v = join(left, ";") + ";";
        if (!set_keys(path, "Removed Associations", {{mime, v}})) return werr;
    }
    const char *xd = getenv("XDG_CURRENT_DESKTOP");
    for (auto &x : split(xd ? xd : "KDE", ':')) {
        if (x.empty()) continue;
        std::string dp = pjoin(home, lower(x) + "-mimeapps.list");
        if (kget(gget(parse_groups(dp), "Default Applications"), mime))
            if (!set_keys(dp, "Default Applications", {{mime, app_id}})) return werr;
    }
    // KDE apps read the associations through KService's cache: refreshed in the background, as KDE's window does
    detach({"kbuildsycoca6"});
    Defs D = defaults(db);
    std::string cur = current(db, D, mime);
    return Json::obj({{"ok", cur == app_id}, {"def", cur}});
}

Json query(const std::string &mime) {
    if (!mime_ok(mime)) return Json("");
    return Json(strip(sh({"xdg-mime", "query", "default", mime}, 10).out));
}

// ---- CLI table
static std::string py_str(const Json &j) {   // Python str()
    switch (j.type()) {
    case Json::Str: return j.s();
    case Json::Int: return std::to_string(j.i());
    case Json::Bool: return j.b() ? "True" : "False";
    case Json::Null: return "None";
    default: return "";
    }
}
static Json missing(const char *f) { return err(std::string("TypeError: ") + f + "() missing a required argument"); }

SB_FN("filetypes.list_types", [](const Json &) -> Json { return list_types(); });
SB_FN("filetypes.by_ext", [](const Json &a) -> Json {
    if (a.size() < 1) return missing("by_ext");
    return by_ext(a[size_t{0}].truthy() ? py_str(a[size_t{0}]) : "");   // str(ext or "")
});
SB_FN("filetypes.set_default", [](const Json &a) -> Json {
    if (a.size() < 2) return missing("set_default");
    return set_default(py_str(a[size_t{0}]), py_str(a[1]));
});
SB_FN("filetypes.query", [](const Json &a) -> Json {
    if (a.size() < 1) return missing("query");
    return query(py_str(a[size_t{0}]));
});

} // namespace ds::settings::sb::filetypes
