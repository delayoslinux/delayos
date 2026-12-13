// 하는 일: Mac 앱 파일을 읽기 전용으로 살펴봐요 (macback.py 를 옮긴 것). 파일 안의 Info.plist(XML/바이너리),
//          .icns 아이콘(PNG 조각), .pkg(xar) 의 Distribution/PackageInfo, .zip, 7z 로 읽는 .dmg 를 다뤄요.
// 부르는 곳: macapps/main.cpp. 설치 후보의 이름·아이콘과 설치 상태는 스토어 뒷단(store/storeback.cpp)에서 빌려 와요.
#include "macback.h"
#include <expat.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <zlib.h>
#include <algorithm>
#include <cstring>
#include <ctime>
#include <regex>
#include <set>
#include "../store/storeback.h"

namespace ds::mac {
using sk::Json;
using sk::tr;

namespace {
const char *DARLING_PKG = "darling-bin";   // AUR (darling itself is not in the AUR)

std::string table_path() { return sk::env("DELAY_MACAPPS_JSON", "/usr/share/delayos/apps/macapps/macapps.json"); }
std::string cache_dir() { return sk::home() + "/.cache/delayos/macapps"; }

const Json &table() {
    static Json t;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        bool ok = false;
        Json j = Json::parse(sk::read_file(table_path()), &ok);
        t = ok ? j["apps"] : Json::arr();
        if (!t.is_arr()) t = Json::arr();
    }
    return t;
}

bool ends_ci(const std::string &s, const char *suf) {
    size_t n = strlen(suf);
    return s.size() >= n && sk::lower(s.substr(s.size() - n)) == suf;
}
bool ends(const std::string &s, std::string_view suf) { return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0; }
std::string strip_app(const std::string &s) { return ends(s, ".app") ? s.substr(0, s.size() - 4) : s; }

// os.path.abspath(os.path.expanduser(p))
std::string abspath(std::string p) {
    if (p == "~" || sk::starts(p, "~/")) p = sk::home() + p.substr(1);
    if (p.empty() || p[0] != '/') {
        char cwd[4096];
        p = std::string(getcwd(cwd, sizeof cwd) ? cwd : "/") + "/" + p;
    }
    std::vector<std::string> out;
    for (auto &c : sk::split(p, '/')) {
        if (c.empty() || c == ".") continue;
        if (c == "..") { if (!out.empty()) out.pop_back(); continue; }
        out.push_back(c);
    }
    return "/" + sk::join(out, "/");
}
std::string rstrip_slash(std::string s) { while (s.size() > 1 && s.back() == '/') s.pop_back(); return s; }
std::string path_base(const std::string &p) { auto s = rstrip_slash(p); auto k = s.rfind('/'); return k == std::string::npos ? s : s.substr(k + 1); }

// ---------------------------------------------------------------- sha1 (the icon cache name, as hashlib)
std::string sha1_hex(const std::string &msg) {
    uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    std::string m = msg;
    uint64_t bits = uint64_t(msg.size()) * 8;
    m += char(0x80);
    while (m.size() % 64 != 56) m += char(0);
    for (int i = 7; i >= 0; i--) m += char((bits >> (i * 8)) & 0xFF);
    auto rol = [](uint32_t x, int n) { return (x << n) | (x >> (32 - n)); };
    for (size_t o = 0; o < m.size(); o += 64) {
        uint32_t w[80];
        for (int i = 0; i < 16; i++)
            w[i] = uint32_t(uint8_t(m[o + 4 * i])) << 24 | uint32_t(uint8_t(m[o + 4 * i + 1])) << 16 | uint32_t(uint8_t(m[o + 4 * i + 2])) << 8 | uint8_t(m[o + 4 * i + 3]);
        for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; i++) {
            uint32_t f, k;
            if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6; }
            uint32_t t = rol(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    char buf[41];
    for (int i = 0; i < 5; i++) snprintf(buf + 8 * i, 9, "%08x", h[i]);
    return buf;
}

// ---------------------------------------------------------------- plist (XML and binary, top-level dict, scalar values)
using Dict = std::vector<std::pair<std::string, std::string>>;

struct XmlPlist {
    Dict d;
    int depth = 0;           // element depth (plist=1, dict=2, values=3)
    std::string key, text, tag;
    bool in_key = false;
};
void xp_start(void *u, const char *name, const char **) {
    auto *p = static_cast<XmlPlist *>(u);
    p->depth++;
    p->text.clear();
    p->tag = name;
    if (p->depth == 3 && (!strcmp(name, "true") || !strcmp(name, "false")) && !p->key.empty()) {
        p->d.emplace_back(p->key, !strcmp(name, "true") ? "True" : "");
        p->key.clear();
    }
}
void xp_end(void *u, const char *name) {
    auto *p = static_cast<XmlPlist *>(u);
    if (p->depth == 3) {
        if (!strcmp(name, "key")) p->key = p->text;
        else if (!p->key.empty()) {
            if (!strcmp(name, "string") || !strcmp(name, "integer") || !strcmp(name, "real")) p->d.emplace_back(p->key, p->text);
            p->key.clear();
        }
    }
    p->text.clear();
    p->depth--;
}
void xp_text(void *u, const char *s, int n) { static_cast<XmlPlist *>(u)->text.append(s, n); }

bool parse_xml_plist(const std::string &data, Dict &out) {
    XmlPlist p;
    XML_Parser x = XML_ParserCreate(nullptr);
    XML_SetUserData(x, &p);
    XML_SetElementHandler(x, xp_start, xp_end);
    XML_SetCharacterDataHandler(x, xp_text);
    bool ok = XML_Parse(x, data.data(), int(data.size()), 1) != XML_STATUS_ERROR;
    XML_ParserFree(x);
    if (ok) out = std::move(p.d);
    return ok;
}

bool parse_bplist(const std::string &d, Dict &out) {
    if (d.size() < 40 || d.compare(0, 8, "bplist00") != 0) return false;
    const auto *b = reinterpret_cast<const uint8_t *>(d.data());
    size_t n = d.size();
    auto be = [&](size_t off, int len) -> uint64_t { uint64_t v = 0; for (int i = 0; i < len && off + i < n; i++) v = v << 8 | b[off + i]; return v; };
    size_t tr0 = n - 32;
    int osz = b[tr0 + 6], rsz = b[tr0 + 7];
    uint64_t nobj = be(tr0 + 8, 8), top = be(tr0 + 16, 8), tab = be(tr0 + 24, 8);
    if (osz < 1 || osz > 8 || rsz < 1 || rsz > 8 || tab + nobj * osz > n || top >= nobj) return false;
    auto obj_off = [&](uint64_t i) -> size_t { return i < nobj ? size_t(be(tab + i * osz, osz)) : n; };
    // count of an object: low nibble, or 0xF + an int object
    auto count = [&](size_t &off) -> uint64_t {
        uint64_t c = b[off] & 0xF;
        off++;
        if (c == 0xF && off < n) { int k = 1 << (b[off] & 0xF); c = be(off + 1, k); off += 1 + k; }
        return c;
    };
    // a scalar as Python str(): strings, ints, reals, bools; "" for the rest
    auto scalar = [&](uint64_t i, bool &is_str) -> std::string {
        is_str = false;
        size_t off = obj_off(i);
        if (off >= n) return "";
        uint8_t m = b[off] >> 4;
        if (b[off] == 0x09) return "True";
        if (b[off] == 0x08) return "";
        if (m == 0x1) { int k = 1 << (b[off] & 0xF); int64_t v = int64_t(be(off + 1, k)); return std::to_string(v); }
        if (m == 0x5) { size_t o = off; uint64_t c = count(o); is_str = true; return o + c <= n ? d.substr(o, c) : ""; }
        if (m == 0x6) {   // UTF-16BE -> UTF-8
            size_t o = off; uint64_t c = count(o); is_str = true;
            std::string s;
            for (uint64_t k = 0; k < c && o + 2 * k + 1 < n; k++) {
                uint32_t u = uint32_t(be(o + 2 * k, 2));
                if (u >= 0xD800 && u < 0xDC00 && k + 1 < c) { uint32_t lo = uint32_t(be(o + 2 * k + 2, 2)); u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00); k++; }
                if (u < 0x80) s += char(u);
                else if (u < 0x800) { s += char(0xC0 | u >> 6); s += char(0x80 | (u & 63)); }
                else if (u < 0x10000) { s += char(0xE0 | u >> 12); s += char(0x80 | (u >> 6 & 63)); s += char(0x80 | (u & 63)); }
                else { s += char(0xF0 | u >> 18); s += char(0x80 | (u >> 12 & 63)); s += char(0x80 | (u >> 6 & 63)); s += char(0x80 | (u & 63)); }
            }
            return s;
        }
        return "";
    };
    size_t off = obj_off(top);
    if (off >= n || (b[off] >> 4) != 0xD) return false;
    uint64_t c = count(off);
    for (uint64_t k = 0; k < c; k++) {
        bool ks = false, vs = false;
        std::string key = scalar(be(off + k * rsz, rsz), ks);
        std::string val = scalar(be(off + (c + k) * rsz, rsz), vs);
        if (ks) out.emplace_back(key, val);
    }
    return true;
}

// _plist_info: {} when the data is no plist
bool plist_info(const std::string &data, Dict &pi) {
    Dict d;
    if (!parse_bplist(data, d) && !parse_xml_plist(data, d)) return false;
    auto g = [&](const char *k) { for (auto &[a, v] : d) if (a == k) return v; return std::string(); };
    std::string nm = g("CFBundleDisplayName");
    if (nm.empty()) nm = g("CFBundleName");
    std::string ver = g("CFBundleShortVersionString");
    if (ver.empty()) ver = g("CFBundleVersion");
    pi = {{"name", nm}, {"bundleId", g("CFBundleIdentifier")}, {"version", ver}, {"iconFile", g("CFBundleIconFile")}, {"minOS", g("LSMinimumSystemVersion")}};
    return true;
}
std::string pget(const Dict &pi, const char *k) { for (auto &[a, v] : pi) if (a == k) return v; return ""; }

// ---------------------------------------------------------------- icns -> png (largest PNG chunk)
std::string icns_to_png(const std::string &data, const std::string &dest) {
    if (data.size() < 16 || data.compare(0, 4, "icns") != 0) return "";
    std::string best;
    size_t pos = 8;
    while (pos + 8 <= data.size()) {
        size_t ln = size_t(uint8_t(data[pos + 4])) << 24 | size_t(uint8_t(data[pos + 5])) << 16 | size_t(uint8_t(data[pos + 6])) << 8 | uint8_t(data[pos + 7]);
        if (ln < 8) break;
        std::string chunk = data.substr(pos + 8, ln - 8);
        if (chunk.compare(0, 8, "\x89PNG\r\n\x1a\n") == 0 && chunk.size() > best.size() && chunk.size() < 3u * 1024 * 1024) best = chunk;
        pos += ln;
    }
    if (best.empty()) return "";
    sk::mkdirs(dest.substr(0, dest.rfind('/')));
    return sk::write_file(dest, best) ? dest : "";
}

std::string icon_dest(const std::string &path) {
    struct stat st{};
    stat(path.c_str(), &st);
    std::string key = path + "|" + std::to_string((long long)st.st_size) + "|" + std::to_string((long long)st.st_mtim.tv_sec);
    return cache_dir() + "/" + sha1_hex(key).substr(0, 16) + ".png";
}

// (^|/)([^/]+)\.app/Contents/Info\.plist$ : returns the start of group 2, npos when no match
size_t app_plist_at(const std::string &p) {
    static const std::string tail = ".app/Contents/Info.plist";
    if (!ends(p, tail) || p.size() == tail.size()) return std::string::npos;
    size_t end = p.size() - tail.size();
    size_t s = p.rfind('/', end - 1);
    s = s == std::string::npos ? 0 : s + 1;
    return s < end ? s : std::string::npos;
}
std::string pick_app(const std::vector<std::string> &paths) {
    std::string best;
    bool have = false;
    for (auto &p : paths) {
        size_t s = app_plist_at(p);
        if (s == std::string::npos || p.substr(0, s).find(".app/") != std::string::npos) continue;
        if (!have || std::count(p.begin(), p.end(), '/') < std::count(best.begin(), best.end(), '/')) { best = p; have = true; }
    }
    return best;
}
std::vector<std::string> top_apps(const std::vector<std::string> &paths) {
    std::set<std::string> r;
    static const size_t tl = std::string(".app/Contents/Info.plist").size();
    for (auto &p : paths) {
        size_t s = app_plist_at(p);
        if (s != std::string::npos && p.substr(0, s).find(".app/") == std::string::npos) r.insert(p.substr(s, p.size() - tl - s));
    }
    return {r.begin(), r.end()};
}

// ---------------------------------------------------------------- 7z
struct List { int rc = 0; std::vector<std::string> paths; std::map<std::string, long long> sizes; };
List z7_list(const std::string &archive, int timeout = 120) {
    List l;
    auto r = sk::sh({"7z", "l", "-slt", "-ba", "-sns-", "-sccUTF-8", archive}, timeout);
    l.rc = r.rc;
    std::string cur;
    for (auto &line : sk::lines(r.out)) {
        if (sk::starts(line, "Path = ")) { cur = sk::replace_all(line.substr(7), "\\", "/"); l.paths.push_back(cur); }
        else if (sk::starts(line, "Size = ") && !cur.empty()) { char *e; long long v = strtoll(line.c_str() + 7, &e, 10); if (e != line.c_str() + 7 && !*e) l.sizes[cur] = v; }
    }
    return l;
}
std::string z7_read(const std::string &archive, const std::string &member, size_t limit = 8u << 20) {
    auto r = sk::sh({"7z", "x", "-so", "-y", "-sns-", archive, member}, 120);
    if (r.rc == 127 && r.out.empty()) return "";
    if (r.rc != 0 && r.out.empty()) return "";
    return r.out.substr(0, limit);
}

std::vector<std::string> strs_of(const Json &a) { std::vector<std::string> v; for (size_t i = 0; i < a.size(); i++) v.push_back(a[i].s()); return v; }

void apply_plist(Json &info, const Dict &pi, const std::string &appdir) {
    std::string nm = pget(pi, "name");
    if (nm.empty()) nm = strip_app(appdir);
    info.set("appName", nm);
    info.set("bundleId", pget(pi, "bundleId"));
    info.set("version", pget(pi, "version"));
    info.set("minOS", pget(pi, "minOS"));
    info.set("names", Json::arr({nm, strip_app(appdir)}));
}

void icon_from(Json &info, const Dict &pi, const std::function<std::string(const std::string &)> &read, const std::string &dest,
               const std::vector<std::string> &icns_members) {
    std::vector<std::string> names;
    std::string f = pget(pi, "iconFile");
    if (!f.empty()) names.push_back(ends_ci(f, ".icns") ? f : f + ".icns");
    int extra = 0;
    for (auto &m : icns_members) {
        std::string b = sk::basename(m);
        if (std::find(names.begin(), names.end(), b) != names.end()) continue;
        if (extra++ >= 3) break;
        names.push_back(b);
    }
    for (auto &n : names) {
        std::string data = read(n);
        if (data.empty()) continue;
        std::string out = icns_to_png(data, dest);
        if (!out.empty()) { info.set("icon", out); return; }
    }
}

void from_archive_7z(std::string archive, Json &info, const std::string &dest) {
    List l = z7_list(archive);
    if (l.paths.empty()) return;
    std::string plist = pick_app(l.paths), tmp;
    if (plist.empty()) {
        // 7z shows the partitions of the image (4.hfs, disk image.apfs ...): pull the volume out to the cache and look inside
        std::vector<std::string> vols;
        for (auto &p : l.paths) { std::string lp = sk::lower(p); if (ends(lp, ".hfs") || ends(lp, ".hfsx") || ends(lp, ".apfs")) vols.push_back(p); }
        std::stable_sort(vols.begin(), vols.end(), [&](const std::string &a, const std::string &b) { return l.sizes[a] > l.sizes[b]; });
        if (!vols.empty() && l.sizes[vols[0]] < (4LL << 30)) {
            struct statvfs vs{};
            long long free_b = statvfs(sk::home().c_str(), &vs) == 0 ? (long long)vs.f_bavail * vs.f_frsize : 0;
            if (l.sizes[vols[0]] * 1.2 < free_b) {
                sk::mkdirs(cache_dir());
                std::string tpl = cache_dir() + "/vol-XXXXXX";
                if (mkdtemp(tpl.data())) {
                    tmp = tpl;
                    sk::sh({"7z", "x", "-y", "-sns-", "-o" + tmp, archive, vols[0]}, 600);
                    std::string inner = tmp + "/" + vols[0];
                    if (access(inner.c_str(), F_OK) == 0) {
                        archive = inner;
                        l = z7_list(archive);
                        plist = pick_app(l.paths);
                    }
                }
            }
        }
    }
    auto apps = top_apps(l.paths);
    info.set("apps", Json::strs(apps));
    info.set("readOk", true);
    if (!plist.empty()) {
        Dict pi;
        plist_info(z7_read(archive, plist), pi);
        std::string appdir = plist.substr(0, plist.size() - std::string("/Contents/Info.plist").size());
        apply_plist(info, pi, sk::basename(appdir));
        std::string res = plist.substr(0, plist.size() - std::string("Info.plist").size()) + "Resources/";
        long depth = std::count(plist.begin(), plist.end(), '/') + 1;
        std::vector<std::string> icns;
        for (auto &p : l.paths) if (sk::starts(p, res) && ends(p, ".icns") && std::count(p.begin(), p.end(), '/') == depth) icns.push_back(p);
        icon_from(info, pi, [&](const std::string &rel) { return z7_read(archive, res + rel); }, dest, icns);
    } else {
        Json pk = Json::arr();
        for (auto &p : l.paths) { std::string lp = sk::lower(p); if ((ends(lp, ".pkg") || ends(lp, ".mpkg")) && pk.size() < 5) pk.push(sk::basename(p)); }
        info.set("pkgs", pk);
    }
    if (!tmp.empty()) sk::sh({"rm", "-rf", tmp}, 60);
}

void from_app_dir(const std::string &path, Json &info, const std::string &dest) {
    std::string base = path_base(path);
    std::string data;
    if (!sk::read_file(path + "/Contents/Info.plist", data, 8u << 20)) return;
    Dict pi;
    plist_info(data, pi);
    info.set("readOk", true);
    info.set("apps", Json::arr({strip_app(base)}));
    apply_plist(info, pi, base);
    std::string res = path + "/Contents/Resources";
    std::vector<std::string> members;
    for (auto &f : sk::glob_ext(res, ".icns")) members.push_back(sk::basename(f));
    icon_from(info, pi, [&](const std::string &rel) { std::string s; sk::read_file(res + "/" + rel, s, 16u << 20); return s; }, dest, members);
}

// ---------------------------------------------------------------- zip (central directory; stored / deflate)
struct Zip {
    std::string d;
    struct E { std::string name; uint32_t method, csize, usize, local; };
    std::vector<E> es;
    static uint32_t u16(const std::string &s, size_t o) { return o + 2 <= s.size() ? uint8_t(s[o]) | uint8_t(s[o + 1]) << 8 : 0; }
    static uint32_t u32(const std::string &s, size_t o) { return o + 4 <= s.size() ? u16(s, o) | u16(s, o + 2) << 16 : 0; }
    bool open(const std::string &path) {
        if (!sk::read_file(path, d, size_t(2) << 30)) return false;
        if (d.size() < 22) return false;
        size_t eocd = std::string::npos;
        for (size_t i = d.size() - 22 + 1; i-- > 0 && d.size() - i < 66000;)
            if (u32(d, i) == 0x06054b50) { eocd = i; break; }
        if (eocd == std::string::npos) return false;
        uint32_t cnt = u16(d, eocd + 10), off = u32(d, eocd + 16);
        size_t p = off;
        for (uint32_t k = 0; k < cnt && u32(d, p) == 0x02014b50; k++) {
            uint32_t nl = u16(d, p + 28), xl = u16(d, p + 30), cl = u16(d, p + 32);
            es.push_back({d.substr(p + 46, nl), u16(d, p + 10), u32(d, p + 20), u32(d, p + 24), u32(d, p + 42)});
            p += 46 + nl + xl + cl;
        }
        return true;
    }
    std::string read(const std::string &name) const {
        for (auto &e : es) {
            if (e.name != name) continue;
            size_t lo = e.local;
            if (u32(d, lo) != 0x04034b50) return "";
            size_t dat = lo + 30 + u16(d, lo + 26) + u16(d, lo + 28);
            if (dat + e.csize > d.size()) return "";
            if (e.method == 0) return d.substr(dat, e.csize);
            if (e.method != 8) return "";
            std::string out(e.usize, '\0');
            z_stream z{};
            if (inflateInit2(&z, -15) != Z_OK) return "";
            z.next_in = (Bytef *)d.data() + dat; z.avail_in = e.csize;
            z.next_out = (Bytef *)out.data(); z.avail_out = e.usize;
            int rc = inflate(&z, Z_FINISH);
            inflateEnd(&z);
            return rc == Z_STREAM_END ? out : "";
        }
        return "";
    }
};

void from_zip(const std::string &path, Json &info, const std::string &dest) {
    Zip z;
    if (!z.open(path)) return;
    std::vector<std::string> names;
    for (auto &e : z.es) names.push_back(e.name);
    std::string plist = pick_app(names);
    if (plist.empty()) return;
    info.set("readOk", true);
    info.set("apps", Json::strs(top_apps(names)));
    Dict pi;
    plist_info(z.read(plist), pi);
    apply_plist(info, pi, sk::basename(plist.substr(0, plist.size() - std::string("/Contents/Info.plist").size())));
    std::string base = plist.substr(0, plist.size() - std::string("Info.plist").size()) + "Resources/";
    std::vector<std::string> icns;
    for (auto &n : names) if (sk::starts(n, base) && ends(n, ".icns") && n.find('/', base.size()) == std::string::npos) icns.push_back(n);
    icon_from(info, pi, [&](const std::string &rel) { return z.read(base + rel); }, dest, icns);
}

// ---------------------------------------------------------------- .pkg (xar): Distribution / PackageInfo
struct El { std::string tag; std::map<std::string, std::string> at; std::string text; int depth; };
bool parse_xml(const std::string &data, std::vector<El> &els) {
    struct P { std::vector<El> *els; std::vector<size_t> stack; int depth = 0; } p{&els, {}, 0};
    XML_Parser x = XML_ParserCreate(nullptr);
    XML_SetUserData(x, &p);
    XML_SetElementHandler(x, [](void *u, const char *n, const char **a) {
        auto *p = static_cast<P *>(u);
        El e{n, {}, {}, p->depth++};
        for (int i = 0; a[i]; i += 2) e.at[a[i]] = a[i + 1];
        p->stack.push_back(p->els->size());
        p->els->push_back(std::move(e));
    }, [](void *u, const char *) { auto *p = static_cast<P *>(u); p->depth--; p->stack.pop_back(); });
    XML_SetCharacterDataHandler(x, [](void *u, const char *s, int n) {
        auto *p = static_cast<P *>(u);
        if (!p->stack.empty()) (*p->els)[p->stack.back()].text.append(s, n);
    });
    bool ok = XML_Parse(x, data.data(), int(data.size()), 1) != XML_STATUS_ERROR;
    XML_ParserFree(x);
    return ok && !els.empty();
}
std::string at(const El &e, const char *k) { auto it = e.at.find(k); return it == e.at.end() ? "" : it->second; }

void from_pkg(const std::string &path, Json &info) {
    auto member = [&](const char *name) -> std::string {
        std::vector<std::vector<std::string>> cmds = {{"bsdtar", "-xOf", path, name}, {"7z", "x", "-so", "-y", path, name}};
        for (auto &argv : cmds) {
            if (!sk::have(argv[0])) continue;
            auto r = sk::sh(argv, 60);
            if (!r.out.empty()) return r.out.substr(0, 4u << 20);
        }
        return "";
    };
    std::vector<std::string> ids, names, apps = strs_of(info["apps"]);
    auto bundles = [&](const std::vector<El> &els) {
        for (auto &e : els) {
            if (e.tag != "bundle") continue;
            if (!at(e, "id").empty()) ids.push_back(at(e, "id"));
            std::string bp = at(e, "path");
            if (ends(bp, ".app")) apps.push_back(strip_app(sk::basename(bp)));
        }
    };
    std::string data = member("Distribution");
    if (!data.empty()) {
        std::vector<El> els;
        if (parse_xml(data, els)) {
            info.set("readOk", true);
            std::string t;
            for (auto &e : els) if (e.depth == 1 && e.tag == "title") { t = sk::strip(e.text); break; }
            if (!t.empty() && !sk::starts(t, "SU_TITLE") && !sk::starts(t, "DISTRIBUTION_TITLE") && !sk::starts(t, "TITLE") && t.substr(0, 3).find('_') == std::string::npos)
                names.push_back(t);
            for (auto &e : els) if (e.depth == 1 && e.tag == "product") { ids.push_back(at(e, "id")); info.set("version", at(e, "version")); break; }
            for (auto &e : els) {
                if (e.tag != "pkg-ref") continue;
                if (!at(e, "id").empty()) ids.push_back(at(e, "id"));
                if (!at(e, "version").empty() && info["version"].s().empty()) info.set("version", at(e, "version"));
            }
            bundles(els);
        }
    } else {
        data = member("PackageInfo");
        std::vector<El> els;
        if (!data.empty() && parse_xml(data, els)) {
            info.set("readOk", true);
            const El &root = els[0];
            ids.push_back(at(root, "identifier"));
            info.set("version", at(root, "version"));
            std::string loc = at(root, "install-location");
            // a component package that installs into /usr/local or /opt is a command-line tool
            info.set("cli", sk::starts(loc, "/usr/local") || sk::starts(loc, "/opt") || sk::starts(loc, "/usr/bin") || sk::starts(loc, "/Library/Developer/CommandLineTools"));
            bundles(els);
        }
    }
    info.set("apps", Json::strs(apps));
    std::vector<std::string> uniq;
    for (auto &i : ids) if (!i.empty() && std::find(uniq.begin(), uniq.end(), i) == uniq.end()) uniq.push_back(i);
    if (uniq.size() > 8) uniq.resize(8);
    info.set("pkgIds", Json::strs(uniq));
    if (!uniq.empty() && info["bundleId"].s().empty()) info.set("bundleId", uniq[0]);
    std::vector<std::string> nm = names;
    nm.insert(nm.end(), apps.begin(), apps.end());
    info.set("names", Json::strs(nm));
    if (!names.empty()) info.set("appName", names[0]);
    else if (!apps.empty()) info.set("appName", apps[0]);
}

std::string kind_of(const std::string &path) {
    std::string low = sk::lower(rstrip_slash(path));
    struct stat st{};
    if (stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
        struct stat s2{};
        return stat((path + "/Contents/Info.plist").c_str(), &s2) == 0 && S_ISREG(s2.st_mode) ? "app" : "unknown";
    }
    if (ends(low, ".dmg") || ends(low, ".sparseimage")) return "dmg";
    if (ends(low, ".pkg") || ends(low, ".mpkg")) return "pkg";
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) return "unknown";
    unsigned char h[8] = {};
    size_t got = fread(h, 1, 8, f);
    fclose(f);
    std::string head(reinterpret_cast<char *>(h), got);
    static const char *MAGIC[] = {"\xfe\xed\xfa\xce", "\xfe\xed\xfa\xcf", "\xce\xfa\xed\xfe", "\xcf\xfa\xed\xfe", "\xca\xfe\xba\xbe", "\xbe\xba\xfe\xca", "\xca\xfe\xba\xbf"};
    std::string h4 = head.substr(0, 4);
    for (int i = 0; i < 7; i++) {
        if (h4 != std::string(MAGIC[i], 4)) continue;
        // a fat binary shares its magic with Java class files: there bytes 4-7 are the class version (>= 45)
        uint32_t v = got >= 8 ? uint32_t(h[4]) << 24 | uint32_t(h[5]) << 16 | uint32_t(h[6]) << 8 | h[7] : 0;
        if (i < 4 || v < 30) return "macho";
    }
    if (h4 == "xar!") return "pkg";
    if (ends(low, ".zip") && head.substr(0, 2) == "PK") return "zip";
    if (h4 == "koly" || h4 == std::string("\x78\x01\x73\x0d", 4)) return "dmg";
    return "unknown";
}

// ---------------------------------------------------------------- table matching
bool id_match(const std::string &pattern, const std::string &ident) {
    std::string p = sk::lower(pattern), i = sk::lower(ident);
    if (i.empty()) return false;
    if (!p.empty() && p.back() == '*') return sk::starts(i, p.substr(0, p.size() - 1));
    return i == p;
}

const Json *find_entry(const std::vector<std::string> &bundle_ids, const std::vector<std::string> &names) {
    const Json &t = table();
    for (auto &e : t.items())
        for (size_t k = 0; k < e["ids"].size(); k++)
            for (auto &b : bundle_ids) if (id_match(e["ids"][k].s(), b)) return &e;
    std::vector<std::string> want;
    for (auto &n : names) { std::string w = norm(n); if (w.size() >= 2) want.push_back(w); }
    for (auto &e : t.items()) {
        std::vector<std::string> keys{norm(e["name"].s())};
        for (size_t k = 0; k < e["names"].size(); k++) keys.push_back(norm(e["names"][k].s()));
        for (auto &w : want) if (std::find(keys.begin(), keys.end(), w) != keys.end()) return &e;
    }
    return nullptr;
}

Json index_app(const std::string &pkg) {
    // only from the Store's cached index (building it here would take long)
    struct stat st{};
    if (stat((sk::home() + "/.cache/delayos/store/index.json").c_str(), &st) != 0) return Json();
    return ds::store::back::brief(pkg);
}

Json cand(const Json &c, const ds::store::back::Installed &inst, const std::string &def) {
    std::string src = c["source"].s(), pkg = c["pkg"].s();
    Json a = src != "aur" ? index_app(pkg) : Json();
    std::string nm = c["name"].truthy() ? tr(c["name"].s()) : "";
    if (nm.empty()) nm = a.is_obj() ? a["name"].s() : (def.empty() ? pkg : def);
    std::string icon = a.is_obj() ? a["icon"].s() : "";
    if (icon.empty()) icon = pkg;
    Json r = Json::obj({{"id", pkg}, {"source", src}, {"pkg", pkg}, {"name", nm}, {"icon", icon},
                        {"summary", a.is_obj() ? a["summary"].s() : ""}, {"nogui", c["nogui"].truthy()}});
    r.set("installed", src == "flathub" ? inst.flatpak.count(sk::lower(pkg)) > 0 : inst.repo.count(pkg) > 0);
    return r;
}

bool offerable(const Json &c) {
    static std::set<std::string> repo;
    static bool have = false;
    if (c["source"].s() != "repo" || c["installed"].b()) return true;
    if (!have) {
        for (auto &n : sk::split_ws(sk::sh({"pacman", "-Slq"}, 20).out)) repo.insert(n);
        have = true;
    }
    return repo.empty() || repo.count(c["pkg"].s()) > 0;
}

Json resolve(const Json &e) {
    auto inst = ds::store::back::installed_set();
    Json b = e["builtin"];
    if (b.is_obj()) b.set("label", tr(b["label"].s()));
    std::string name = tr(e["name"].s());
    Json r = Json::obj({{"name", name}, {"cat", tr(e["cat"].s())}, {"note", tr(e["note"].s())}, {"win", e["win"].s()},
                        {"web", e["web"].s()}, {"link", e["link"].s()}, {"builtin", b}});
    Json lin = Json::arr(), alt = Json::arr();
    for (size_t i = 0; i < e["linux"].size(); i++) { Json c = cand(e["linux"][i], inst, name); if (offerable(c)) lin.push(c); }
    for (size_t i = 0; i < e["alt"].size(); i++) { Json c = cand(e["alt"][i], inst, ""); if (offerable(c)) alt.push(c); }
    // an installed candidate goes first (e.g. Chrome is preinstalled from the DelayOS repo)
    std::stable_sort(lin.items().begin(), lin.items().end(), [](const Json &x, const Json &y) { return x["installed"].b() && !y["installed"].b(); });
    r.set("linux", lin);
    r.set("alt", alt);
    const char *v = lin.size() ? "linux" : b.truthy() ? "builtin" : !e["link"].s().empty() ? "link" : alt.size() ? "alt"
                  : !e["win"].s().empty() ? "win" : !e["web"].s().empty() ? "web" : "none";
    r.set("verdict", v);
    return r;
}

Json darling_status() { return Json::obj({{"installed", sk::have("darling")}, {"pkg", DARLING_PKG}, {"yay", sk::have("yay")}}); }
} // namespace

// 'Google Chrome 131.0.dmg' -> 'googlechrome' (letters and Hangul only; version and platform words dropped)
std::string norm(const std::string &s0) {
    std::string s = sk::lower(path_base(s0));
    static const std::regex ext(R"(\.(dmg|pkg|mpkg|app|zip)$)"), ver(R"([\s_\-.]*v?\d+([._]\d+)*[a-z]?\d*)"),
        noise("(installer|setup|install|universal|arm64|aarch64|x8664|x64|intel|applesilicon|macos|macosx|osx|darwin|mac|latest|stable|release)$");
    s = std::regex_replace(s, ext, "");
    s = std::regex_replace(s, ver, " ");
    std::string o;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) { o += char(c); i++; continue; }
        if (c >= 0xEA && c <= 0xED && i + 2 < s.size()) {   // Hangul syllables U+AC00..U+D7A3 are 3-byte sequences
            uint32_t u = (c & 0x0F) << 12 | (uint8_t(s[i + 1]) & 0x3F) << 6 | (uint8_t(s[i + 2]) & 0x3F);
            if (u >= 0xAC00 && u <= 0xD7A3) o.append(s, i, 3);
            i += 3;
            continue;
        }
        i += c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    }
    s = o;
    for (int k = 0; k < 4; k++) {
        std::string t = std::regex_replace(s, noise, "");
        if (t == s || t.empty()) break;
        s = t;
    }
    return s;
}

Json store_search(const std::string &name) {
    std::string want = norm(name);
    if (want.size() < 2) return Json::obj({{"exact", Json::arr()}, {"similar", Json::arr()}});
    Json res = ds::store::back::search(sk::strip(name), 12);
    std::vector<Json> exact, similar;
    for (auto &a : res.items()) {
        Json c = Json::obj({{"id", a["id"].s()}, {"source", a["source"].s()}, {"pkg", a["pkg"].s()}, {"name", a["name"].s()}, {"icon", a["icon"].s()},
                            {"summary", a["summary"].s()}, {"installed", a["installed"].truthy()}, {"verified", a["verified"].truthy()}});
        std::string n = norm(a["name"].s());
        if (n == want) exact.push_back(c);
        else if (n.find(want) != std::string::npos) similar.push_back(c);
    }
    std::stable_sort(exact.begin(), exact.end(), [](const Json &x, const Json &y) {
        auto k = [](const Json &c) { return std::make_pair(!c["verified"].b(), c["source"].s() != "flathub"); };
        return k(x) < k(y);
    });
    Json ex = Json::arr(), sim = Json::arr();
    for (size_t i = 0; i < exact.size() && i < 2; i++) ex.push(exact[i]);
    for (size_t i = 0; i < similar.size() && i < 3; i++) sim.push(similar[i]);
    return Json::obj({{"exact", ex}, {"similar", sim}});
}

std::vector<std::string> darling_argv(const std::string &path, const std::string &kind) {
    std::string inner = "/Volumes/SystemRoot" + abspath(path);
    std::vector<std::string> cmd;
    if (kind == "pkg") cmd = {"darling", "shell", "sudo", "installer", "-pkg", inner, "-target", "/"};
    else if (kind == "dmg") cmd = {"darling", "shell", "hdiutil", "attach", inner};
    else if (kind == "macho") cmd = {"darling", "shell", inner};
    else cmd = {"darling", "shell"};
    cmd.insert(cmd.begin(), {"konsole", "--hold", "-e"});
    return cmd;
}
std::vector<std::string> darling_install_argv() { return {"konsole", "--hold", "-e", "/usr/lib/delayos/delay-aur", DARLING_PKG}; }

Json analyze(const std::string &path0) {
    std::string path = abspath(path0);
    struct stat st{};
    bool exists = stat(path.c_str(), &st) == 0;
    Json info = Json::obj({{"path", path}, {"file", path_base(path)}, {"kind", "unknown"}, {"exists", exists}, {"appName", ""}, {"bundleId", ""},
                           {"version", ""}, {"minOS", ""}, {"icon", ""}, {"apps", Json::arr()}, {"names", Json::arr()}, {"readOk", false},
                           {"cli", false}, {"have7z", sk::have("7z")}, {"entry", Json()}, {"verdict", "none"}, {"darling", darling_status()}});
    if (!exists) { info.set("error", tr("파일을 찾을 수 없습니다.")); return info; }
    std::string kind = kind_of(path);
    info.set("kind", kind);
    std::string dest = icon_dest(path);
    if (kind == "dmg") {
        if (info["have7z"].b()) {
            from_archive_7z(path, info, dest);
            if (info["readOk"].b() && !info["apps"].size() && !info["pkgs"].truthy()) info.set("cli", true);
        }
    } else if (kind == "pkg") from_pkg(path, info);
    else if (kind == "app") from_app_dir(path, info, dest);
    else if (kind == "zip") from_zip(path, info, dest);
    else if (kind == "macho") { info.set("readOk", true); info.set("cli", true); info.set("appName", info["file"].s()); }
    static const std::regex stem_re(R"(\.(dmg|pkg|mpkg|app|zip|sparseimage)$)", std::regex::icase), ver_re(R"([\s_\-.]*v?\d+([._]\d+)+.*$)");
    std::string stem = std::regex_replace(info["file"].s(), stem_re, "");
    if (info["appName"].s().empty()) {
        std::string a = sk::strip(sk::replace_all(sk::replace_all(std::regex_replace(stem, ver_re, ""), "_", " "), "-", " "));
        info.set("appName", a.empty() ? stem : a);
    }
    std::vector<std::string> names;
    for (auto &n : strs_of(info["names"])) if (!n.empty()) names.push_back(n);
    names.push_back(info["appName"].s());
    names.push_back(stem);
    std::vector<std::string> ids;
    if (!info["bundleId"].s().empty()) ids.push_back(info["bundleId"].s());
    for (auto &i : strs_of(info["pkgIds"])) if (!i.empty()) ids.push_back(i);
    const Json *e = kind == "macho" ? nullptr : find_entry(ids, names);
    if (e) {
        Json r = resolve(*e);
        info.set("verdict", r["verdict"].s());
        info.set("entry", r);
    } else if (info["cli"].b()) info.set("verdict", "cli");
    else info.set("verdict", "unknown");   // the dialog now asks store_search(appName)
    info.erase("names");
    return info;
}
} // namespace ds::mac
