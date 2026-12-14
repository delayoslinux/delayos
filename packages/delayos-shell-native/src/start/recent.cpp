// 하는 일: recent.h 구현 (xbel 을 줄 단위로 훑어요: <bookmark href=… modified=… visited=…> 와 <mime:mime-type type=…>).
#include "start/recent.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>

namespace ds::recent {
namespace {
std::string attr(const char *line, const char *name) {
    // the attribute itself: name after a space and before "=" (G33: "type" first matched inside "mime:mime-type", so
    // every file had no MIME type and the document icon)
    const char *p = line;
    size_t n = strlen(name);
    for (;;) {
        p = strstr(p, name);
        if (!p) return {};
        if (p > line && (p[-1] == ' ' || p[-1] == '\t') && p[n] == '=') break;
        p += n;
    }
    p += n;
    if (*p != '=' || (p[1] != '"' && p[1] != '\'')) return {};
    char q = p[1];
    const char *a = p + 2, *b = strchr(a, q);
    return b ? std::string(a, size_t(b - a)) : std::string();
}
std::string url_decode(const std::string &s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size()) { o += char(strtol(s.substr(i + 1, 2).c_str(), nullptr, 16)); i += 2; }
        else o += s[i];
    }
    return o;
}
std::string xml_unescape(std::string s) {
    static const struct { const char *e, *c; } m[] = {{"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}};
    for (auto &x : m) for (size_t p; (p = s.find(x.e)) != std::string::npos;) s.replace(p, strlen(x.e), x.c);
    return s;
}
}

std::vector<Doc> load(size_t max) {
    const char *x = getenv("XDG_DATA_HOME");
    std::string base = x && *x ? x : std::string(getenv("HOME") ? getenv("HOME") : "/tmp") + "/.local/share";
    FILE *f = fopen((base + "/recently-used.xbel").c_str(), "re");
    std::vector<Doc> out;
    if (!f) return out;
    struct E { std::string stamp; Doc d; };
    std::vector<E> all;
    char *line = nullptr;
    size_t cap = 0;
    E cur;
    bool in = false;
    while (getline(&line, &cap, f) > 0) {
        if (const char *b = strstr(line, "<bookmark ")) {
            std::string href = attr(b, "href");
            in = !href.compare(0, 7, "file://");
            if (!in) continue;
            cur = E{};
            cur.d.path = url_decode(xml_unescape(href.substr(7)));
            std::string m = attr(b, "modified"), v = attr(b, "visited");
            cur.stamp = std::max(m, v);   // ISO 8601 strings sort as times
        }
        if (!in) continue;
        if (const char *m = strstr(line, "<mime:mime-type")) {
            std::string t = attr(m, "type");
            // image/png → image-x-generic: the icon theme has the generic media icons, not one per format, and a missing
            // name fell back to the document icon (G33)
            for (const char *g : {"image/", "audio/", "video/"})
                if (!t.compare(0, strlen(g), g) && t != "image/svg+xml") { t = std::string(g, strlen(g) - 1) + "/x-generic"; break; }
            for (auto &c : t) if (c == '/') c = '-';
            cur.d.icon = t;
        }
        if (strstr(line, "</bookmark>")) { all.push_back(std::move(cur)); in = false; }
    }
    free(line);
    fclose(f);
    std::stable_sort(all.begin(), all.end(), [](const E &a, const E &b) { return a.stamp > b.stamp; });
    const char *home = getenv("HOME");
    std::string h = home ? home : "";
    for (auto &e : all) {
        if (out.size() >= max) break;
        struct stat st;
        // documents only (the Start list shows files, not folders), and only those still there
        if (stat(e.d.path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) continue;
        bool dup = false;
        for (auto &o : out) if (o.path == e.d.path) { dup = true; break; }
        if (dup) continue;
        Doc d = std::move(e.d);
        size_t s = d.path.rfind('/');
        d.name = d.path.substr(s + 1);
        d.where = d.path.substr(0, s);
        if (!h.empty() && d.where.compare(0, h.size(), h) == 0) d.where = "~" + d.where.substr(h.size());
        if (d.icon.empty()) d.icon = "text-x-generic";
        out.push_back(std::move(d));
    }
    return out;
}
}
