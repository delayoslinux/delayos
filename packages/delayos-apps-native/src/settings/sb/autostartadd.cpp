// 하는 일: 시작 프로그램에 앱(.desktop 복사)이나 스크립트(Exec=<스크립트> 새 .desktop)를 넣고, 이 페이지가 넣은 것(X-DelayOS-Added=true)을 보여 주고 빼요. sb/autostartadd.py 를 옮겼어요.
// 부르는 곳: 설정 앱 pages/StartupAdd.qml ("sb.autostartadd.<함수>").
#include "autostartadd.h"

#include <algorithm>
#include <climits>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>

#include "defaultapps.h"

namespace ds::settings::sb::autostartadd {

static const char *MARK = "X-DelayOS-Added";

static std::string dir() {
    std::string x = env("XDG_CONFIG_HOME");
    return (x.empty() ? home() + "/.config" : x) + "/autostart";
}
static bool entry(const std::string &path, defaultapps::Section &e) { return defaultapps::ini_section(path, "Desktop Entry", e); }
static std::string sget(const defaultapps::Section &e, std::string_view k, std::string_view def = "") {
    auto it = e.find(k);
    return it != e.end() ? it->second : std::string(def);
}

static bool valid_utf8(std::string_view s) {
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        if (!n || i + n > s.size()) return false;
        uint32_t cp = n == 1 ? c : n == 2 ? c & 0x1F : n == 3 ? c & 0x0F : c & 0x07;
        for (size_t k = 1; k < n; k++) {
            unsigned char x = s[i + k];
            if ((x >> 6) != 2) return false;
            cp = (cp << 6) | (x & 0x3F);
        }
        if ((n == 2 && cp < 0x80) || (n == 3 && cp < 0x800) || (n == 4 && (cp < 0x10000 || cp > 0x10FFFF)) || (cp >= 0xD800 && cp <= 0xDFFF))
            return false;
        i += n;
    }
    return true;
}
// str.splitlines()
static std::vector<std::string> py_splitlines(std::string_view s) {
    std::vector<std::string> o;
    std::string cur;
    bool any = false;
    for (size_t k = 0; k < s.size(); k++) {
        unsigned char c = s[k];
        size_t skip = 0;
        if (c == '\n' || c == '\v' || c == '\f' || c == 0x1c || c == 0x1d || c == 0x1e) skip = 1;
        else if (c == '\r') skip = (k + 1 < s.size() && s[k + 1] == '\n') ? 2 : 1;
        else if (c == 0xC2 && k + 1 < s.size() && (unsigned char)s[k + 1] == 0x85) skip = 2;
        else if (c == 0xE2 && k + 2 < s.size() && (unsigned char)s[k + 1] == 0x80 &&
                 ((unsigned char)s[k + 2] == 0xA8 || (unsigned char)s[k + 2] == 0xA9)) skip = 3;
        if (skip) { o.push_back(cur); cur.clear(); any = false; k += skip - 1; continue; }
        cur += (char)c;
        any = true;
    }
    if (any) o.push_back(cur);
    return o;
}
static bool write_lines(const std::string &path, const std::vector<std::string> &ls) {
    std::string tmp = path + ".tmp", text = join(ls, "\n") + "\n";
    FILE *f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool good = fwrite(text.data(), 1, text.size(), f) == text.size();
    good = fclose(f) == 0 && good;
    if (!good || rename(tmp.c_str(), path.c_str()) != 0) { unlink(tmp.c_str()); return false; }
    return true;
}
static Json fail(const char *msg) { return Json::obj({{"ok", false}, {"msg", msg}}); }
static bool by_name(const Json &a, const Json &b) { return lower(a["name"].s()) < lower(b["name"].s()); }

// the apps of the menu, and whether each is in the startup list already
Json apps() {
    std::vector<std::string> have;
    for (auto &f : glob_ext(dir(), ".desktop")) have.push_back(basename(f));
    Json res = Json::arr();
    for (auto &a : defaultapps::desktop_apps()) {
        bool in = std::find(have.begin(), have.end(), basename(a.file)) != have.end();
        res.push(Json::obj({{"id", a.id}, {"name", a.name}, {"icon", a.icon}, {"comment", a.comment}, {"file", a.file}, {"added", in}}));
    }
    std::stable_sort(res.items().begin(), res.items().end(), by_name);
    return res;
}

// copy an app's .desktop file into the startup list (on, marked as added here)
Json add_app(const std::string &src) {
    if (!ends(src, ".desktop") || !is_file(src)) return fail("missing");
    std::string d = dir();
    mkdirs(d);
    std::string data;
    if (!read_file(src, data) || !valid_utf8(data)) return fail("unreadable");
    // keys that would keep it from starting (or hide it from the 시작 프로그램 list)
    static const char *drop[] = {"Hidden", "NoDisplay", "X-KDE-autostart-enabled", "X-GNOME-Autostart-enabled",
                                 "X-KDE-autostart-condition", "X-KDE-autostart-phase", "OnlyShowIn", "NotShowIn",
                                 "DBusActivatable", "X-DelayOS-Added"};
    std::vector<std::string> res;
    std::string group;
    for (auto &l : py_splitlines(data)) {
        std::string s = strip(l);
        if (starts(s, "[") && ends(s, "]")) {
            group = s;
            res.push_back(l);
            if (s == "[Desktop Entry]") { res.push_back("Hidden=false"); res.push_back(std::string(MARK) + "=true"); }
            continue;
        }
        if (group == "[Desktop Entry]") {
            bool skip = false;
            for (auto *k : drop) {
                if (!starts(s, k)) continue;
                size_t p = strlen(k);
                while (p < s.size() && isspace((unsigned char)s[p])) p++;
                if (p < s.size() && s[p] == '=') { skip = true; break; }
            }
            if (skip) continue;
        }
        res.push_back(l);
    }
    if (!write_lines(d + "/" + basename(src), res)) return err("OSError: cannot write " + d + "/" + basename(src));
    return ok(true);
}

// a path as one Exec argument (desktop entry spec: \ " ` $ escaped, % doubled; the file stores each backslash twice)
static std::string quote(const std::string &p) {
    std::string q;
    for (char c : p) {
        if (c == '\\' || c == '"' || c == '`' || c == '$') q += '\\';
        q += c;
    }
    q = replace_all(q, "%", "%%");
    return "\"" + replace_all(q, "\\", "\\\\") + "\"";
}

// a startup entry that runs a script (or any program file) at login
Json add_script(const std::string &arg) {
    std::string in = expand_user(strip(arg));
    char buf[PATH_MAX];
    if (in.empty() || !::realpath(in.c_str(), buf)) return fail("missing");
    std::string path = buf;
    if (!is_file(path)) return fail("missing");
    if (path.find('\n') != std::string::npos || path.find('\r') != std::string::npos) return fail("name");
    std::string low = lower(path), exe;
    if (access(path.c_str(), X_OK) == 0) exe = quote(path);
    else if (ends(low, ".sh") || ends(low, ".bash")) exe = "/bin/bash " + quote(path);
    else if (ends(low, ".py")) exe = "/usr/bin/python3 " + quote(path);
    else return fail("noexec");
    std::string d = dir();
    mkdirs(d);
    std::string base = basename(path), slug;
    bool prev_bad = false;                         // re.sub(r"[^A-Za-z0-9._-]+", "_", base)
    for (char c : base) {
        bool good = ((unsigned char)c < 0x80 && isalnum((unsigned char)c)) || c == '.' || c == '_' || c == '-';
        if (good) slug += c;
        else if (!prev_bad) slug += '_';
        prev_bad = !good;
    }
    size_t a = slug.find_first_not_of("._"), b = slug.find_last_not_of("._");
    slug = a == std::string::npos ? "" : slug.substr(a, b - a + 1);
    if (slug.empty()) slug = "script";
    std::string dst = d + "/delayos-script-" + slug + ".desktop";
    for (int n = 2; exists(dst); n++) {
        defaultapps::Section e;
        if (entry(dst, e) && sget(e, MARK) == "true" && sget(e, "X-DelayOS-Script") == path) break;   // the same script: rewrite it
        dst = d + fmt("/delayos-script-%s-%d.desktop", slug.c_str(), n);
    }
    if (!write_lines(dst, {"[Desktop Entry]", "Type=Application", "Name=" + replace_all(base, "\n", " "), "Comment=" + path,
                           "Exec=" + exe, "Icon=application-x-shellscript", "Terminal=false", "Hidden=false",
                           std::string(MARK) + "=true", "X-DelayOS-Script=" + path}))
        return err("OSError: cannot write " + dst);
    return ok(true);
}

// the entries this page added
Json added() {
    Json res = Json::arr();
    for (auto &f : glob_ext(dir(), ".desktop")) {
        defaultapps::Section e;
        if (!entry(f, e) || sget(e, MARK) != "true") continue;
        std::string scr = sget(e, "X-DelayOS-Script"), b = basename(f);
        res.push(Json::obj({{"file", b}, {"name", sget(e, "Name", b)}, {"icon", sget(e, "Icon")}, {"script", !scr.empty()}, {"path", scr}}));
    }
    std::stable_sort(res.items().begin(), res.items().end(), by_name);
    return res;
}

// remove an entry this page added (only those: system ones are turned off on the 시작 프로그램 page)
Json remove(const std::string &fname0) {
    std::string fname = basename(fname0), p = dir() + "/" + fname;
    defaultapps::Section e;
    if (!ends(fname, ".desktop") || !is_file(p) || !entry(p, e) || sget(e, MARK) != "true") return ok(false);
    return ok(unlink(p.c_str()) == 0);
}

// ---------------------------------------------------------------- CLI table
static std::string pystr(const Json &j) {
    switch (j.type()) {
    case Json::Str: return j.s();
    case Json::Null: return "None";
    case Json::Bool: return j.b() ? "True" : "False";
    default: return j.dump();
    }
}
static Json missing(const char *fn, const char *arg) {
    return err(fmt("TypeError: %s() missing 1 required positional argument: '%s'", fn, arg));
}
SB_FN("autostartadd.apps", [](const Json &) -> Json { return apps(); });
SB_FN("autostartadd.add_app", [](const Json &a) -> Json { return a.size() < 1 ? missing("add_app", "src") : add_app(pystr(a[size_t{0}])); });
SB_FN("autostartadd.add_script", [](const Json &a) -> Json { return a.size() < 1 ? missing("add_script", "path") : add_script(pystr(a[size_t{0}])); });
SB_FN("autostartadd.added", [](const Json &) -> Json { return added(); });
SB_FN("autostartadd.remove", [](const Json &a) -> Json { return a.size() < 1 ? missing("remove", "fname") : remove(pystr(a[size_t{0}])); });

} // namespace ds::settings::sb::autostartadd
