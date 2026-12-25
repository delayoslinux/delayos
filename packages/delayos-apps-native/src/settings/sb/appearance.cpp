// 하는 일: 겉모습 설정(라이트/다크, 강조색, 배경 화면, 독/작업 표시줄, 모든 앱 보기, 애니메이션 속도)을 읽고 바꿔요. sb/appearance.py 를 옮겼어요.
// 부르는 곳: 설정 앱 components/Appearance.qml, pages/Personalisation·Background·Colours·Accessibility ("sb.appearance.<함수>"), delay-shell-layout sync-look (reapply_scheme).
#include "appearance.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>

namespace ds::settings::sb::appearance {

static const char *DARK_SCHEME = "DelayDark";
static const char *LIGHT_SCHEME = "DelayLight";
static const char *DEFAULT_ACCENT = "#4D6BFE";
static const char *DARK_LNF = "org.delayos.dark.desktop";
static const char *LIGHT_LNF = "org.delayos.light.desktop";
static const char *IMG_EXT[] = {".png", ".jpg", ".jpeg", ".webp", ".svg", ".avif", ".jxl"};

static std::vector<std::string> scheme_dirs() { return {home() + "/.local/share/color-schemes", "/usr/share/color-schemes"}; }
static std::vector<std::string> wall_dirs() { return {home() + "/.local/share/wallpapers", "/usr/share/wallpapers"}; }
static std::string shell_native() { return home() + "/.config/delayos/shell-native"; }

// ---------------------------------------------------------------- Python-like parsing helpers
// Python float(str): surrounding blanks, '_' between digits, inf/nan words
static bool py_float(std::string_view in, double &v) {
    std::string s = strip(in), t;
    if (s.empty()) return false;
    for (size_t k = 0; k < s.size(); k++) {
        if (s[k] == '_') {
            if (k == 0 || k + 1 >= s.size() || !isdigit((unsigned char)s[k - 1]) || !isdigit((unsigned char)s[k + 1])) return false;
            continue;
        }
        t += s[k];
    }
    std::string l = lower(t), body = (l[0] == '+' || l[0] == '-') ? l.substr(1) : l;
    if (body == "inf" || body == "infinity" || body == "nan") {
        v = body == "nan" ? NAN : (l[0] == '-' ? -INFINITY : INFINITY);
        return true;
    }
    for (char c : t) if (!strchr("0123456789+-.eE", c)) return false;
    char *end = nullptr;
    v = strtod(t.c_str(), &end);
    return end && *end == 0 && end != t.c_str();
}
// Python int(str, base)
static bool py_int(std::string_view in, long long &v, int base = 10) {
    std::string s = strip(in);
    size_t k = 0;
    bool neg = false;
    if (k < s.size() && (s[k] == '+' || s[k] == '-')) neg = s[k++] == '-';
    if (base == 16 && k + 1 < s.size() && s[k] == '0' && (s[k + 1] == 'x' || s[k + 1] == 'X')) {
        k += 2;
        if (k < s.size() && s[k] == '_') k++;
    }
    if (k >= s.size()) return false;
    long long r = 0;
    bool prev_digit = false;
    for (; k < s.size(); k++) {
        char c = s[k];
        if (c == '_') { if (!prev_digit || k + 1 >= s.size()) return false; prev_digit = false; continue; }
        int d = isdigit((unsigned char)c) ? c - '0' : (base == 16 && isxdigit((unsigned char)c)) ? (tolower(c) - 'a' + 10) : -1;
        if (d < 0 || d >= base) return false;
        r = r * base + d;
        if (r > (1LL << 52)) r = 1LL << 52;   // big enough for any value used here
        prev_digit = true;
    }
    if (!prev_digit) return false;
    v = neg ? -r : r;
    return true;
}
static std::string py_repr(std::string_view s) {
    std::string o = "'";
    for (char c : s) { if (c == '\\' || c == '\'') o += '\\'; o += c; }
    return o + "'";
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
static bool ends_img(const std::string &name) {
    std::string l = lower(name);
    for (auto *e : IMG_EXT) if (ends(l, e)) return true;
    return false;
}
// write path via path.tmp + rename (Python: open(tmp) + os.replace)
static bool write_tmp_replace(const std::string &path, std::string_view data) {
    std::string tmp = path + ".tmp";
    FILE *f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool good = fwrite(data.data(), 1, data.size(), f) == data.size();
    good = fclose(f) == 0 && good;
    if (!good || rename(tmp.c_str(), path.c_str()) != 0) { remove(tmp.c_str()); return false; }
    return true;
}

// ---------------------------------------------------------------- accent (syskit.read_accent)
static std::string user_kdeglobals_accent() {
    std::string data;
    if (!read_file(home() + "/.config/kdeglobals", data)) return "";
    std::string group;
    for (auto &raw : lines(data)) {
        std::string line = strip(raw);
        if (starts(line, "[")) group = line;
        else if (group == "[General]" && starts(line, "AccentColor=")) {
            auto p = split(line.substr(12), ',');
            if (p.size() < 3) return "";
            long long c[3];
            for (int k = 0; k < 3; k++) if (!py_int(p[k], c[k])) return "";
            std::string o = "#";
            for (long long x : c) o += x < 0 ? fmt("-%X", (unsigned)-x) : fmt("%02X", (unsigned)x);
            return o;
        }
    }
    return "";
}
std::string read_accent() {
    std::string v = kread("delayosrc", "Appearance", "Accent", "");
    if (v.size() == 7 && v[0] == '#' && std::all_of(v.begin() + 1, v.end(), [](char c) { return isxdigit((unsigned char)c); })) {
        for (auto &c : v) c = (char)toupper((unsigned char)c);
        return v;
    }
    return user_kdeglobals_accent();
}

static std::string t(const char *key, const char *d = "") { return kread("delayosrc", "Appearance", key, d); }

// ---------------------------------------------------------------- state
static std::string default_wp() {
    std::string c = current_wallpaper();
    if (!c.empty()) return c;
    for (const char *n : {"DelayOrbit", "DelaySignal"})
        for (auto &d : wall_dirs()) if (is_dir(d + "/" + n)) return d + "/" + n;
    return "";
}
Json state() {
    std::string scheme = kread("kdeglobals", "General", "ColorScheme", DARK_SCHEME);
    std::string mode = t("Mode", "");
    if (mode != "light" && mode != "dark" && mode != "auto") mode = contains(lower(scheme), "light") ? "light" : "dark";
    // delay-shell-layout writes [Shell] layout / autohide (the setters only call it); "Layout" is from older builds
    std::string layout = kread("delayosrc", "Shell", "layout", "");
    if (layout.empty()) layout = kread("delayosrc", "Shell", "Layout", "taskbar");
    if (layout != "split" && layout != "dock" && layout != "taskbar") layout = "taskbar";
    std::string acc = read_accent();
    return Json::obj({{"mode", mode}, {"scheme", scheme}, {"accent", acc.empty() ? std::string(DEFAULT_ACCENT) : acc},
                      {"accentName", t("AccentName", "블루")}, {"layout", layout},
                      {"autohide", kread("delayosrc", "Shell", "autohide", "false") == "true"},
                      {"wallpaper", default_wp()}, {"allapps", allapps_style()}, {"motion", motion_level()}});
}

// ---------------------------------------------------------------- animation speed
std::string motion_level() {
    double f;
    if (!py_float(kread("kdeglobals", "KDE", "AnimationDurationFactor", "0.25"), f)) return "on";
    return f <= 0 ? "off" : f < 0.2 ? "fast" : "on";
}
Json set_motion(const Json &level) {
    const char *v = nullptr;
    if (level.is_str()) {
        if (level.s() == "on") v = "0.25";
        else if (level.s() == "fast") v = "0.125";
        else if (level.s() == "off") v = "0";
    }
    if (!v) return ok(false);
    // --notify: KWin and Plasma take the new speed at once
    int rc = sh({"kwriteconfig6", "--notify", "--file", "kdeglobals", "--group", "KDE", "--key", "AnimationDurationFactor", v}, 10).rc;
    return ok(rc == 0);
}

// ---------------------------------------------------------------- colour schemes
static std::string scheme_path(const std::string &name) {
    for (auto &d : scheme_dirs()) if (is_file(d + "/" + name + ".colors")) return d + "/" + name + ".colors";
    return "";
}
// _hex_rgb: false + Python's ValueError text on a bad piece
static bool hex_rgb(std::string_view h, long long rgb[3], std::string *err) {
    size_t a = 0;
    while (a < h.size() && h[a] == '#') a++;
    h = h.substr(a);
    for (int k = 0; k < 3; k++) {
        std::string_view piece = (size_t)k * 2 < h.size() ? h.substr(k * 2, 2) : std::string_view();
        if (!py_int(piece, rgb[k], 16)) {
            if (err) *err = "ValueError: invalid literal for int() with base 16: " + py_repr(piece);
            return false;
        }
    }
    return true;
}
static long long pyround(double x) { return (long long)std::nearbyint(x); }   // round half to even, as Python

// copy the scheme to ~/.local/share/color-schemes with every accent role replaced (always from the shipped one)
static bool write_scheme_accent(const std::string &name, const std::string &hexcol, std::string *err) {
    std::string src = scheme_dirs()[1] + "/" + name + ".colors";
    if (!is_file(src)) src = scheme_path(name);
    if (src.empty()) return false;
    long long c[3];
    if (!hex_rgb(hexcol, c, err)) return false;
    std::string acc = fmt("%lld,%lld,%lld", c[0], c[1], c[2]);
    bool dark = !contains(lower(name), "light");
    const double base[3] = {dark ? 42.0 : 255.0, dark ? 42.0 : 255.0, dark ? 46.0 : 255.0};
    long long sv[3], lv[3];
    for (int k = 0; k < 3; k++) {
        sv[k] = pyround(base[k] + (double)(c[k] - (long long)base[k]) * 0.22);
        lv[k] = std::min(255LL, pyround((double)c[k] + (double)(255 - c[k]) * (dark ? 0.32 : 0)));
    }
    std::string soft = fmt("%lld,%lld,%lld", sv[0], sv[1], sv[2]), link = fmt("%lld,%lld,%lld", lv[0], lv[1], lv[2]);
    std::string data;
    if (!read_file(src, data)) return false;
    std::string group, res;
    for (auto &ln0 : py_splitlines(data)) {
        std::string ln = ln0;
        if (ln.size() >= 2 && ln.front() == '[' && ln.back() == ']' && ln.find('\n') == std::string::npos) {
            group = ln.substr(1, ln.size() - 2);
        } else if (ln.find('=') != std::string::npos) {
            std::string k = ln.substr(0, ln.find('='));
            bool colors = starts(group, "Colors:"), sel = group == "Colors:Selection";
            if (k == "DecorationFocus" || k == "DecorationHover") ln = k + "=" + acc;
            else if (colors && k == "ForegroundActive" && !sel) ln = k + "=" + acc;
            else if (colors && k == "ForegroundLink" && !sel) ln = k + "=" + link;
            else if (sel && k == "BackgroundNormal") ln = k + "=" + acc;
            else if (sel && k == "BackgroundAlternate") ln = k + "=" + soft;
        }
        res += ln;
        res += '\n';
    }
    if (res.empty()) res = "\n";   // "\n".join([]) + "\n"
    mkdirs(scheme_dirs()[0]);
    return write_tmp_replace(scheme_dirs()[0] + "/" + name + ".colors", res);
}

static bool apply_scheme(std::string name, const std::string &hexcol, std::string *err) {
    write_scheme_accent(DARK_SCHEME, hexcol, err);
    if (!err->empty()) return false;
    write_scheme_accent(LIGHT_SCHEME, hexcol, err);
    if (!err->empty()) return false;
    if (scheme_path(name).empty()) name = contains(name, "Light") ? "BreezeLight" : "BreezeDark";
    // plasma-apply-colorscheme ignores the name when --accent-color is given (Plasma 6.5+): two calls
    if (kread("kdeglobals", "General", "ColorScheme", "") != name) {
        sh({"plasma-apply-colorscheme", name}, 20);
        // the glass theme and the window frames now, next to the accent call below. The shell does the same when
        // it sees the palette flip (theme.cpp TH-19), but only after its re-read delay: the frames were the last
        // thing on screen to change, 0.18 s after the click. Its own run then finds nothing left to do.
        // 주의(성능): 창 테두리가 가장 늦게 바뀌던 것을 앞당겨요. 셸이 나중에 다시 불러도 할 일이 없어요.
        // (redirected: sh() reads the output pipes to their end, and the detached script would hold them open)
        sh({"sh", "-c", "setsid -f delay-shell-layout sync-look >/dev/null 2>&1 </dev/null"}, 5);
    }
    sh({"plasma-apply-colorscheme", "--accent-color", hexcol}, 20);
    long long c[3];
    if (!hex_rgb(hexcol, c, err)) return false;
    std::string rgb = fmt("%lld,%lld,%lld", c[0], c[1], c[2]);
    kwrite("kdeglobals", "General", "AccentColor", rgb);
    kwrite("kdeglobals", "General", "LastUsedCustomAccentColor", rgb);
    // announce the palette once more now that kdeglobals holds it (else the dock shows the previous accent)
    sh({"dbus-send", "--session", "--type=signal", "/KGlobalSettings", "org.kde.KGlobalSettings.notifyChange", "int32:0", "int32:0"}, 5);
    return true;
}

Json reapply_scheme() {
    std::string scheme = kread("kdeglobals", "General", "ColorScheme", DARK_SCHEME);
    if (scheme != DARK_SCHEME && scheme != LIGHT_SCHEME) return ok(false);
    std::string acc = read_accent();
    if (acc.empty()) acc = DEFAULT_ACCENT;
    std::string_view h = acc;
    if (!h.empty() && h[0] == '#') h.remove_prefix(1);
    if (h.size() != 6 || !std::all_of(h.begin(), h.end(), [](char c) { return isxdigit((unsigned char)c); })) acc = DEFAULT_ACCENT;
    if (!starts(acc, "#")) acc = "#" + acc;
    for (auto &c : acc) c = (char)toupper((unsigned char)c);
    std::string e;
    bool r = apply_scheme(scheme, acc, &e);
    if (!e.empty()) return err(e);
    return ok(r);
}

Json set_accent(const std::string &hex0, const std::string &name) {
    std::string hexcol = hex0;
    for (auto &c : hexcol) c = (char)toupper((unsigned char)c);
    kwrite("delayosrc", "Appearance", "Accent", hexcol);
    if (!name.empty()) kwrite("delayosrc", "Appearance", "AccentName", name);
    std::string scheme = kread("kdeglobals", "General", "ColorScheme", DARK_SCHEME);
    if (scheme != DARK_SCHEME && scheme != LIGHT_SCHEME) scheme = DARK_SCHEME;
    std::string e;
    apply_scheme(scheme, hexcol, &e);
    if (!e.empty()) return err(e);
    return ok(true);
}

Json set_mode(const std::string &mode) {
    kwrite("delayosrc", "Appearance", "Mode", mode);
    std::string acc = read_accent();
    if (acc.empty()) acc = DEFAULT_ACCENT;
    std::string e;
    if (mode == "auto") {
        // Plasma 6.5+: automatic light/dark look-and-feel switching by sunset/sunrise
        kwrite("kdeglobals", "KDE", "AutomaticLookAndFeel", "true");
        kwrite("kdeglobals", "KDE", "DefaultLightLookAndFeel", LIGHT_LNF);
        kwrite("kdeglobals", "KDE", "DefaultDarkLookAndFeel", DARK_LNF);
        // Refresh the timezone in case it changed while Settings was open.
        tzset();
        const auto now = std::time(nullptr);
        std::tm local{};
        const int h = localtime_r(&now, &local) ? local.tm_hour : 12;
        apply_scheme(7 <= h && h < 18 ? LIGHT_SCHEME : DARK_SCHEME, acc, &e);
    } else {
        kwrite("kdeglobals", "KDE", "AutomaticLookAndFeel", "false");
        apply_scheme(mode == "dark" ? DARK_SCHEME : LIGHT_SCHEME, acc, &e);
    }
    if (!e.empty()) return err(e);
    // plain images get their day/night sibling too
    std::string cur = current_wallpaper();
    if (!cur.empty()) sh({"plasma-apply-wallpaperimage", cur}, 20);
    return ok(true);
}

// ---------------------------------------------------------------- wallpapers
// leading "<W>x<H>" of a file name; false when it does not start so
static bool wh(const std::string &f, unsigned long long &w, unsigned long long &h) {
    const char *p = f.c_str();
    if (!isdigit((unsigned char)*p)) return false;
    char *e;
    w = strtoull(p, &e, 10);
    if (*e != 'x' || !isdigit((unsigned char)e[1])) return false;
    h = strtoull(e + 1, nullptr, 10);
    return true;
}
static std::string pick(const std::string &folder) {
    if (!is_dir(folder)) return "";
    std::string best;
    long double area = -1;
    for (auto &f : list_dir(folder)) {
        if (!ends_img(f)) continue;
        unsigned long long w, h;
        long double a = wh(f, w, h) ? (long double)w * (long double)h : 1;
        if (ends(lower(f), ".svg")) a = 1e9;
        if (a > area) { best = folder + "/" + f; area = a; }
    }
    return best;
}
// smallest raster near 1280 px for fast thumbnails
static std::string thumb(const std::string &folder) {
    if (!is_dir(folder)) return "";
    std::vector<std::pair<unsigned long long, std::string>> c;
    for (auto &f : list_dir(folder)) {
        unsigned long long w, h;
        if (wh(f, w, h) && ends_img(f)) c.emplace_back(w > 1280 ? w - 1280 : 1280 - w, folder + "/" + f);
    }
    if (c.empty()) return pick(folder);
    return std::min_element(c.begin(), c.end())->second;
}

Json wallpapers() {
    Json res = Json::arr();
    std::vector<std::string> seen;
    std::string code = locale_code();
    for (auto &d : wall_dirs()) {
        for (auto &base : list_dir(d)) {
            if (base[0] == '.') continue;                    // glob skips dot files
            std::string pkg = d + "/" + base;
            if (std::find(seen.begin(), seen.end(), base) != seen.end()) continue;
            if (is_dir(pkg)) {
                std::string day = thumb(pkg + "/contents/images"), night = thumb(pkg + "/contents/images_dark");
                if (day.empty() && night.empty()) continue;
                std::string name = base;
                bool okj = false;
                Json meta = Json::parse(read_file(pkg + "/metadata.json"), &okj);
                if (okj && meta.is_obj()) {
                    const Json &kp = meta["KPlugin"];
                    std::string v;
                    if (!starts(code, "en")) {
                        v = kp["Name[" + code + "]"].s();
                        if (v.empty()) v = kp["Name[" + split(code, '_')[0] + "]"].s();
                    }
                    if (v.empty()) v = kp["Name"].s();
                    if (!v.empty()) name = v;
                }
                res.push(Json::obj({{"id", pkg}, {"name", name}, {"day", day.empty() ? night : day},
                                    {"night", night.empty() ? day : night}, {"delay", starts(lower(base), "delay")}}));
            } else if (ends_img(pkg)) {
                size_t dot = base.rfind('.');
                res.push(Json::obj({{"id", pkg}, {"name", dot == 0 || dot == std::string::npos ? base : base.substr(0, dot)},
                                    {"day", pkg}, {"night", pkg}, {"delay", false}}));
            }
            seen.push_back(base);
        }
    }
    std::stable_sort(res.items().begin(), res.items().end(),
                     [](const Json &a, const Json &b) { return a["delay"].b() && !b["delay"].b(); });
    return res;
}

static std::string strip_file_url(std::string v) {
    v = replace_all(v, "file://", "");
    while (!v.empty() && v.back() == '/') v.pop_back();
    return v;
}

// read straight from Plasma's file (no process)
std::string current_wallpaper() {
    if (exists(shell_native())) {
        std::string v = kread("delayosrc", "Appearance", "Wallpaper", "");
        if (!v.empty()) return strip_file_url(v);
    }
    std::string txt;
    if (!read_file(home() + "/.config/plasma-org.kde.plasma.desktop-appletsrc", txt)) return "";
    // regex \[Wallpaper\]\[org\.kde\.image\]\[General\][^\[]*?\nImage=([^\n]+), first match
    static const std::string head = "[Wallpaper][org.kde.image][General]";
    std::string v;
    bool found = false;
    for (size_t at = txt.find(head); at != std::string::npos && !found; at = txt.find(head, at + 1)) {
        for (size_t p = at + head.size(); p < txt.size() && txt[p] != '['; p++) {
            if (txt.compare(p, 7, "\nImage=") == 0 && p + 7 < txt.size() && txt[p + 7] != '\n') {
                size_t e = txt.find('\n', p + 7);
                v = txt.substr(p + 7, e == std::string::npos ? std::string::npos : e - p - 7);
                found = true;
                break;
            }
        }
    }
    if (!found) return "";
    v = strip_file_url(v);
    if (!v.empty() && v.find('/') == std::string::npos)   // Plasma 6 names a package by its name
        for (auto &d : wall_dirs()) if (is_dir(d + "/" + v)) return d + "/" + v;
    return v;
}

Json set_wallpaper(const std::string &path) {
    kwrite("delayosrc", "Appearance", "Wallpaper", path);
    // the native shell draws the wallpaper itself from the key above (no plasmashell to ask)
    if (exists(shell_native())) return ok(true);
    return ok(sh({"plasma-apply-wallpaperimage", path}, 30).rc == 0);
}

// ---------------------------------------------------------------- dock / taskbar
// delay-shell-layout writes [Shell] layout / autohide, the keys state() reads
Json set_layout(const std::string &layout) { return ok(sh({"delay-shell-layout", layout}, 30).rc == 0); }
Json set_autohide(bool on) { return ok(sh({"delay-shell-layout", "autohide", on ? "on" : "off"}, 30).rc == 0); }

// ---------------------------------------------------------------- Start: how 모든 앱 opens
static std::string allapps_user() { return home() + "/.config/delayos/StartAllApps.qml"; }
static std::string allapps_read(const std::string &path) {
    std::string s;
    if (!read_file(path, s)) return "";
    // style\s*:\s*"(list|grid)"
    for (size_t p = s.find("style"); p != std::string::npos; p = s.find("style", p + 1)) {
        size_t q = p + 5;
        while (q < s.size() && isspace((unsigned char)s[q])) q++;
        if (q >= s.size() || s[q] != ':') continue;
        q++;
        while (q < s.size() && isspace((unsigned char)s[q])) q++;
        if (s.compare(q, 6, "\"list\"") == 0) return "list";
        if (s.compare(q, 6, "\"grid\"") == 0) return "grid";
    }
    return "";
}
std::string allapps_style() {
    std::string v = allapps_read(allapps_user());
    if (v.empty()) v = allapps_read("/etc/delayos/StartAllApps.qml");
    return v.empty() ? "list" : v;
}
Json set_allapps(const Json &style) {
    if (!style.is_str() || (style.s() != "list" && style.s() != "grid")) return ok(false);
    mkdirs(dirname(allapps_user()));
    if (!write_tmp_replace(allapps_user(), "import QtQml\nQtObject { property string style: \"" + style.s() + "\" }\n"))
        return err("OSError: cannot write " + allapps_user());
    sh({"delay-shell", "query", "start-allapps", style.s()}, 10);
    return ok(true);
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
SB_FN("appearance.state", [](const Json &) -> Json { return state(); });
SB_FN("appearance.motion_level", [](const Json &) -> Json { return motion_level(); });
SB_FN("appearance.set_motion", [](const Json &a) -> Json { return a.size() < 1 ? missing("set_motion", "level") : set_motion(a[size_t{0}]); });
SB_FN("appearance.reapply_scheme", [](const Json &) -> Json { return reapply_scheme(); });
SB_FN("appearance.set_accent", [](const Json &a) -> Json {
    return a.size() < 1 ? missing("set_accent", "hexcol") : set_accent(pystr(a[size_t{0}]), a.size() > 1 && a[1].truthy() ? pystr(a[1]) : "");
});
SB_FN("appearance.set_mode", [](const Json &a) -> Json { return a.size() < 1 ? missing("set_mode", "mode") : set_mode(pystr(a[size_t{0}])); });
SB_FN("appearance.wallpapers", [](const Json &) -> Json { return wallpapers(); });
SB_FN("appearance.current_wallpaper", [](const Json &) -> Json { return current_wallpaper(); });
SB_FN("appearance.set_wallpaper", [](const Json &a) -> Json {
    return a.size() < 1 ? missing("set_wallpaper", "path") : set_wallpaper(pystr(a[size_t{0}]));
});
SB_FN("appearance.set_layout", [](const Json &a) -> Json { return a.size() < 1 ? missing("set_layout", "layout") : set_layout(pystr(a[size_t{0}])); });
SB_FN("appearance.set_autohide", [](const Json &a) -> Json { return a.size() < 1 ? missing("set_autohide", "on") : set_autohide(a[size_t{0}].truthy()); });
SB_FN("appearance.allapps_style", [](const Json &) -> Json { return allapps_style(); });
SB_FN("appearance.set_allapps", [](const Json &a) -> Json { return a.size() < 1 ? missing("set_allapps", "style") : set_allapps(a[size_t{0}]); });

} // namespace ds::settings::sb::appearance
