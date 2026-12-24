// 하는 일: engine.h 구현.
#include "search/engine.h"
#include "core/i18n.h"
#include "core/launch.h"
#include "search/calc.h"
#include "search/hangul.h"
#include "search/kit.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>
#include <dirent.h>
#include <strings.h>
#include <ctime>
#include <unordered_map>

namespace ds::search {
namespace {
struct SetRow { const char *title, *crumb, *target, *keywords; };
const SetRow kSettings[] = {
#include "search/settings.inc"
};
constexpr size_t kNSettings = sizeof kSettings / sizeof *kSettings;

// settings titles are Korean source strings: other languages take them from /usr/share/delayos/i18n/<lang>.json
// (only the strings of the index are kept)
struct SetLoc { std::string title, crumb, k_title, k_crumb, k_kw; };
std::vector<SetLoc> g_set;
std::string g_set_lang = "?";

// ---- G10: file names under the user folders. Built on the first query of an open and kept 20 s (a few thousand
// names take a few ms to list); depth 4, hidden entries and huge trees skipped.
struct FileHit { std::string name, k, path; bool dir; };
std::vector<FileHit> g_files;
uint64_t g_files_at = 0;
uint64_t mono_ms() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return uint64_t(t.tv_sec) * 1000 + uint64_t(t.tv_nsec / 1000000); }
void scan_dir(const std::string &d, int depth) {
    if (g_files.size() >= 8000) return;
    DIR *dp = opendir(d.c_str());
    if (!dp) return;
    while (dirent *e = readdir(dp)) {
        if (e->d_name[0] == '.') continue;
        std::string p = d + "/" + e->d_name;
        bool dir = e->d_type == DT_DIR;
        if (e->d_type == DT_UNKNOWN) { struct stat st; dir = stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode); }
        if (e->d_type == DT_LNK) continue;
        g_files.push_back({e->d_name, kit::fold(e->d_name), p, dir});
        if (dir && depth > 0) scan_dir(p, depth - 1);
        if (g_files.size() >= 8000) break;
    }
    closedir(dp);
}
void load_files() {
    uint64_t now = mono_ms();
    if (g_files_at && now - g_files_at < 20000) return;
    g_files.clear();
    g_files_at = now;
    const char *h = getenv("HOME");
    if (!h) return;
    for (const char *sub : {"Desktop", "Documents", "Downloads", "Pictures", "Music", "Videos"})
        scan_dir(std::string(h) + "/" + sub, 3);
}
const char *file_icon(const FileHit &f) {
    if (f.dir) return "folder";
    const char *x = strrchr(f.name.c_str(), '.');
    if (!x) return "text-x-generic";
    static const struct { const char *ext, *icon; } map[] = {
        {".png", "image-x-generic"}, {".jpg", "image-x-generic"}, {".jpeg", "image-x-generic"}, {".webp", "image-x-generic"},
        {".gif", "image-x-generic"}, {".svg", "image-svg+xml"}, {".txt", "text-plain"}, {".md", "text-markdown"},
        {".pdf", "application-pdf"}, {".mp3", "audio-x-generic"}, {".ogg", "audio-x-generic"}, {".flac", "audio-x-generic"},
        {".wav", "audio-x-generic"}, {".mp4", "video-x-generic"}, {".mkv", "video-x-generic"}, {".webm", "video-x-generic"},
        {".zip", "package-x-generic"}, {".7z", "package-x-generic"}, {".gz", "package-x-generic"}, {".xz", "package-x-generic"},
        {".exe", "application-x-ms-dos-executable"}, {".iso", "media-optical"}, {".sh", "application-x-shellscript"},
        {".odt", "x-office-document"}, {".docx", "x-office-document"}, {".ods", "x-office-spreadsheet"},
        {".xlsx", "x-office-spreadsheet"}, {".odp", "x-office-presentation"}, {".pptx", "x-office-presentation"},
    };
    for (auto &m : map) if (!strcasecmp(x, m.ext)) return m.icon;
    return "text-x-generic";
}

std::string json_unescape(std::string_view s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] != '\\' || i + 1 >= s.size()) { o += s[i]; continue; }
        char c = s[++i];
        if (c == 'n') o += '\n'; else if (c == 't') o += '\t';
        else if (c == 'u' && i + 4 < s.size()) { kit::utf8_append(o, uint32_t(strtoul(std::string(s.substr(i + 1, 4)).c_str(), nullptr, 16))); i += 4; }
        else o += c;
    }
    return o;
}
// next "…" string starting at or after p; returns false at the end
bool json_str(const char *&p, std::string_view &out) {
    p = strchr(p, '"');
    if (!p) return false;
    const char *a = ++p;
    while (*p && *p != '"') { if (*p == '\\' && p[1]) p++; p++; }
    out = std::string_view(a, size_t(p - a));
    if (*p) p++;
    return true;
}

void load_settings() {
    std::string lang = i18n::lang();
    if (lang == g_set_lang) return;
    g_set_lang = lang;
    std::unordered_map<std::string, std::string> tr;
    if (lang != "ko") {
        std::unordered_map<std::string, int> want;
        for (auto &r : kSettings) { want[r.title] = 1; want[r.crumb] = 1; }
        // crumbs are "부모 › 페이지": their parts are looked up too
        for (auto &r : kSettings) { std::string c = r.crumb; size_t k = c.find(" › "); if (k != std::string::npos) { want[c.substr(0, k)] = 1; want[c.substr(k + 5)] = 1; } }
        std::string l = lang;
        if (const char *v = getenv("LANGUAGE"); v && !strncmp(v, "pt_BR", 5)) l = "pt-BR";
        if (l == "zh") { const char *v = getenv("LANG"); l = v && strstr(v, "TW") ? "zh-TW" : "zh-CN"; }
        FILE *f = fopen(("/usr/share/delayos/i18n/" + l + ".json").c_str(), "re");
        if (!f) f = fopen("/usr/share/delayos/i18n/en.json", "re");
        if (f) {
            char *line = nullptr;
            size_t cap = 0;
            while (getline(&line, &cap, f) > 0) {
                const char *p = line;
                std::string_view k, v;
                if (!json_str(p, k) || !json_str(p, v)) continue;
                std::string key = json_unescape(k);
                if (want.count(key)) tr[key] = json_unescape(v);
            }
            free(line);
            fclose(f);
        }
    }
    auto t = [&](const char *s) -> std::string { auto it = tr.find(s); return it == tr.end() ? s : it->second; };
    g_set.clear();
    g_set.reserve(kNSettings);
    for (auto &r : kSettings) {
        SetLoc s;
        s.title = t(r.title);
        std::string c = r.crumb;
        size_t k = c.find(" › ");
        s.crumb = k == std::string::npos ? t(r.crumb) : t(c.substr(0, k).c_str()) + " › " + t(c.substr(k + 5).c_str());
        if (!strcmp(r.crumb, "설정")) s.crumb = _("Settings");
        s.k_title = kit::fold(s.title);
        // the Korean title stays searchable in every language (people type what they see in guides)
        s.k_kw = kit::fold(std::string(r.keywords) + " " + r.title);
        s.k_crumb = kit::fold(s.crumb);
        g_set.push_back(std::move(s));
    }
}

bool word_start(const std::string &hay, size_t pos) {
    if (pos == 0) return true;
    char c = hay[pos - 1];
    return c == ' ' || c == '-' || c == '_' || c == '.' || c == '(' || c == '/';
}
// 0 = no match; higher = better
int text_score(const std::string &hay, const std::string &q, int exact, int prefix, int word, int sub) {
    if (hay.empty() || q.empty()) return 0;
    size_t p = hay.find(q);
    if (p == std::string::npos) return 0;
    if (p == 0) return hay.size() == q.size() ? exact : prefix;
    for (size_t at = p; at != std::string::npos; at = hay.find(q, at + 1))
        if (word_start(hay, at)) return word;
    return sub;
}

int app_score(const apps::App &a, const std::string &q, bool consonants) {
    int s = text_score(a.k_name, q, 100, 92, 84, 70);
    s = std::max(s, text_score(a.k_name_c, q, 95, 88, 80, 66));
    s = std::max(s, text_score(a.k_generic, q, 76, 72, 64, 52));
    s = std::max(s, text_score(a.k_keywords, q, 62, 62, 58, 44));
    s = std::max(s, text_score(a.k_exec, q, 60, 56, 50, 0));
    if (consonants && !a.k_initials.empty()) s = std::max(s, text_score(a.k_initials, q, 90, 86, 78, 60));
    return s;
}

bool is_url(const std::string &q) {
    if (q.find(' ') != std::string::npos) return false;
    if (!q.compare(0, 7, "http://") || !q.compare(0, 8, "https://")) return q.size() > 9;
    if (!q.compare(0, 4, "www.")) return q.size() > 6;
    static const char *tlds[] = {".com", ".net", ".org", ".io", ".kr", ".co.kr", ".dev", ".app", ".gg", ".tv", ".me", ".de", ".jp", ".eu", ".info"};
    size_t slash = q.find('/');
    std::string host = q.substr(0, slash);
    for (const char *t : tlds) {
        size_t n = strlen(t);
        if (host.size() > n + 1 && !host.compare(host.size() - n, n, t)) return true;
    }
    return false;
}

std::string url_encode(std::string_view s) {
    std::string o;
    char b[4];
    for (unsigned char c : s) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += char(c);
        else { snprintf(b, sizeof b, "%%%02X", c); o += b; }
    }
    return o;
}

struct Shortcut { const char *key, *name, *url; };
const Shortcut kShortcuts[] = {
    {"gg", "Google", "https://www.google.com/search?q="}, {"g", "Google", "https://www.google.com/search?q="},
    {"dd", "DuckDuckGo", "https://duckduckgo.com/?q="}, {"ddg", "DuckDuckGo", "https://duckduckgo.com/?q="},
    {"wp", "Wikipedia", "https://ko.wikipedia.org/wiki/Special:Search?search="},
    {"yt", "YouTube", "https://www.youtube.com/results?search_query="}, {"nv", "Naver", "https://search.naver.com/search.naver?query="},
    {"naver", "Naver", "https://search.naver.com/search.naver?query="}, {"gh", "GitHub", "https://github.com/search?q="},
    {"aur", "AUR", "https://aur.archlinux.org/packages?K="}, {"aw", "ArchWiki", "https://wiki.archlinux.org/index.php?search="},
    {"bing", "Bing", "https://www.bing.com/search?q="}, {"map", "Maps", "https://www.openstreetmap.org/search?query="},
};
} // namespace

std::string web_url(std::string_view q) { return "https://duckduckgo.com/?q=" + url_encode(q); }

void query(std::string_view q0, size_t max_rows, bool web_row, std::vector<Row> &out) {
    out.clear();
    std::string q(q0);
    while (!q.empty() && (q.front() == ' ' || q.front() == '\t')) q.erase(0, 1);
    while (!q.empty() && (q.back() == ' ' || q.back() == '\t')) q.pop_back();
    if (q.empty()) return;

    // ---- answers: calculator, units, currency (CB-23: only answers when there are any)
    calc::Answer a;
    if (calc::eval(q, a)) {
        Row r;
        r.kind = Kind::Calc;
        r.title = a.value;
        r.target = a.value;
        r.subtitle = a.left + " =  ·  " + _("Press Enter to copy");
        r.glyph = "calculator";
        out.push_back(std::move(r));
    }
    std::vector<calc::Answer> conv;
    calc::convert(q, conv, max_rows);
    for (auto &c : conv) {
        if (out.size() >= max_rows) break;
        Row r;
        r.kind = Kind::Unit;
        r.title = c.value;
        r.target = c.value;
        r.subtitle = c.left + " =";
        if (!c.rate_date.empty()) {
            char b[160];
            snprintf(b, sizeof b, _("Exchange rate of %s"), c.rate_date.c_str());
            r.subtitle += "  ·  ";
            r.subtitle += b;
        }
        r.subtitle += "  ·  ";
        r.subtitle += _("Press Enter to copy");
        r.glyph = "arrow-left-right";
        out.push_back(std::move(r));
    }
    if (!out.empty()) return;

    // ---- explicit web shortcut "gg:foo" (CB-24)
    size_t colon = q.find(':');
    if (colon != std::string::npos && colon >= 1 && colon <= 8 && colon + 1 < q.size() && q[colon + 1] != ' ') {
        std::string key = kit::fold(q.substr(0, colon));
        for (auto &s : kShortcuts)
            if (key == s.key) {
                std::string term = q.substr(colon + 1);
                Row r;
                r.kind = Kind::Web;
                char b[512];
                snprintf(b, sizeof b, _("Search %s for “%s”"), s.name, term.c_str());
                r.title = b;
                r.subtitle = _("Web search");
                r.glyph = "globe";
                r.target = s.url + url_encode(term);
                out.push_back(std::move(r));
                break;
            }
    }

    // ---- paths and addresses (KRunner's locations runner)
    if (q[0] == '/' || (q[0] == '~' && (q.size() == 1 || q[1] == '/'))) {
        std::string p = q[0] == '~' ? std::string(getenv("HOME") ? getenv("HOME") : "") + q.substr(1) : q;
        struct stat st;
        if (stat(p.c_str(), &st) == 0) {
            Row r;
            r.kind = Kind::Location;
            r.title = q;
            r.subtitle = _("Open");
            r.icon = S_ISDIR(st.st_mode) ? "folder" : "text-x-generic";
            r.target = p;
            out.push_back(std::move(r));
        }
    } else if (is_url(q)) {
        Row r;
        r.kind = Kind::Location;
        r.title = q;
        r.subtitle = _("Open in the web browser");
        r.icon = "internet-web-browser";
        r.target = q.find("://") == std::string::npos ? "https://" + q : q;
        out.push_back(std::move(r));
    }

    // ---- apps
    std::string k = kit::fold(q);
    bool consonants = hangul::only_consonants(q);
    std::string kc;
    if (consonants) { kc = q; kc.erase(std::remove(kc.begin(), kc.end(), ' '), kc.end()); }
    struct Hit { int score; const apps::App *a; };
    std::vector<Hit> hits;
    for (auto &app : apps::all()) {
        // KCalc next to our Calculator, same icon (G30): left out unless its own name is typed ("kcalc" found nothing
        // but a web search, ko retest 3 P2)
        if (apps::shadowed(app.id) && (k.size() < 3 || text_score(app.k_name, k, 100, 92, 0, 0) == 0)) continue;
        int s = app_score(app, k, false);
        if (consonants) s = std::max(s, text_score(app.k_initials, kc, 90, 86, 78, 60));
        if (s) hits.push_back({s, &app});
    }
    std::stable_sort(hits.begin(), hits.end(), [](const Hit &x, const Hit &y) {
        if (x.a->own != y.a->own) return x.a->own;   // CB-25: DelayOS apps first
        if (x.score != y.score) return x.score > y.score;
        return x.a->name.size() < y.a->name.size();
    });
    for (auto &h : hits) {
        if (out.size() >= max_rows) break;
        Row r;
        r.kind = Kind::App;
        r.title = h.a->name;
        r.subtitle = h.a->generic.empty() ? h.a->comment : h.a->generic;
        r.icon = h.a->icon;
        r.app = h.a;
        r.target = h.a->id;
        out.push_back(std::move(r));
    }

    bool hangul_q = false;
    for (unsigned char c : q) if (c >= 0x80) { hangul_q = true; break; }
    // ---- files (G10): name matches under the user folders, up to 3, prefix before word start before inside
    if (q.size() >= 2 || hangul_q) {
        load_files();
        struct FH { int score; const FileHit *f; };
        std::vector<FH> fh;
        for (auto &f : g_files) {
            int s = text_score(f.k, k, 50, 46, 40, 30);
            if (s) fh.push_back({s, &f});
        }
        std::stable_sort(fh.begin(), fh.end(), [](const FH &x, const FH &y) {
            if (x.score != y.score) return x.score > y.score;
            return x.f->name.size() < y.f->name.size();
        });
        const char *h = getenv("HOME");
        std::string home = h ? h : "";
        size_t n = 0;
        for (auto &x : fh) {
            if (n >= 3 || out.size() >= max_rows) break;
            Row r;
            r.kind = Kind::Recent;
            r.title = x.f->name;
            std::string where = x.f->path.substr(0, x.f->path.rfind('/'));
            if (!home.empty() && !where.compare(0, home.size(), home)) where = "~" + where.substr(home.size());
            r.subtitle = where;
            r.icon = file_icon(*x.f);
            r.target = x.f->path;
            out.push_back(std::move(r));
            n++;
        }
    }

    // ---- settings
    if (out.size() < max_rows && (hangul_q || q.size() >= 2)) {
        load_settings();
        struct SHit { int score; size_t i; };
        std::vector<SHit> sh;
        for (size_t i = 0; i < g_set.size(); i++) {
            int s = std::max(text_score(g_set[i].k_title, k, 60, 56, 50, 40), text_score(g_set[i].k_kw, k, 36, 36, 34, 30));
            if (s) sh.push_back({s, i});
        }
        std::stable_sort(sh.begin(), sh.end(), [](const SHit &x, const SHit &y) { return x.score > y.score; });
        for (auto &h : sh) {
            if (out.size() >= max_rows) break;
            Row r;
            r.kind = Kind::Settings;
            r.title = g_set[h.i].title;
            r.subtitle = g_set[h.i].crumb;
            r.icon = "delayos-settings";
            r.target = kSettings[h.i].target;
            bool dup = false;
            // the same page, or a row titled the same (Power › Game mode and Tools › Game mode, the Game mode app):
            // shown once (global retest M15)
            for (auto &o : out)
                if ((o.kind == Kind::Settings && o.target == r.target) || ((o.kind == Kind::Settings || o.kind == Kind::App) && !strcasecmp(o.title.c_str(), r.title.c_str()))) dup = true;
            if (!dup) out.push_back(std::move(r));
        }
    }

    // ---- "search the web" as the last row (CB-27)
    if (web_row && (out.empty() || out[0].kind != Kind::Web)) {
        Row r;
        r.kind = Kind::Web;
        char b[512];
        snprintf(b, sizeof b, _("Search the web for “%s”"), q.c_str());
        r.title = b;
        r.subtitle = _("Web search");
        r.glyph = "globe";
        r.target = web_url(q);
        out.push_back(std::move(r));
    }
}

bool activate(const Row &r) {
    switch (r.kind) {
    case Kind::Calc:
    case Kind::Unit: kit::copy_text(r.target); return true;
    case Kind::App: return r.app && apps::launch(*r.app);
    case Kind::Settings: return launch::run({"delay-settings", r.target});
    case Kind::Web:
    case Kind::Location: return launch::run({"xdg-open", r.target});
    case Kind::Command: return launch::run({"delay-run-in-terminal", r.target});
    case Kind::Recent: {
        struct stat st {};
        if (!r.target.empty() && r.target.front() == '/' && access("/usr/lib/delayos/delay-open-with-native", X_OK) == 0 &&
            !stat(r.target.c_str(), &st) && S_ISREG(st.st_mode))
            return launch::run({"/usr/lib/delayos/delay-open-with-native", "--auto", r.target});
        return launch::run({"xdg-open", r.target});
    }
    }
    return false;
}
}
