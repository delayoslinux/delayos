// 하는 일: DelayStrap 뒷단(dsback.py 를 그대로 옮긴 것)이에요. 파일 형식과 검사 규칙은 파이썬 판과 같아야 해요:
//          파이썬 런처(launch.c, watch.py, onboard.py, /usr/bin/delaystrap)가 같은 파일을 읽고 써요.
// 부르는 곳: back.h 를 보세요.
#include "back.h"
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <ftw.h>
#include <glob.h>
#include <mutex>
#include <set>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <unistd.h>

namespace dsb {
using sk::tr;

const char *APP = "org.vinegarhq.Sober";
namespace {
std::mutex LOCK;      // config.json: one read-modify-write at a time
std::mutex OLOCK;     // launch.conf and ui.json
std::mutex GLOCK;     // GlobalBasicSettings

std::string HOME() { return sk::home(); }
std::string VAR() { return HOME() + "/.var/app/" + APP; }
std::string CFG() { return VAR() + "/config/sober/config.json"; }
std::string LOGS() { return VAR() + "/data/sober/sober_logs"; }
std::string CONF() { return sk::config_home() + "/delaystrap"; }
std::string OPTS() { return CONF() + "/launch.conf"; }
std::string STAMP() { return CONF() + "/preset.done"; }
std::string DATA() { return sk::data_home(); }
std::string STATE_DIR() {
    std::string s = sk::env("XDG_STATE_HOME");
    return (s.empty() ? HOME() + "/.local/state" : s) + "/delayos/delaystrap";
}
std::string MANIFEST() { return STATE_DIR() + "/flags-manifest.json"; }
std::string HISTORY() { return STATE_DIR() + "/history.json"; }
std::string UI() { return CONF() + "/ui.json"; }
std::string GAMES() { return CONF() + "/games.json"; }
std::string WITH() { return CONF() + "/with.list"; }
std::string MODS_STATE() { return CONF() + "/mods.json"; }
std::string OVERLAY() { return VAR() + "/data/sober/asset_overlay"; }
std::string GBS() { return VAR() + "/data/sober/appData/GlobalBasicSettings_13.xml"; }
std::string APPS_DIR() { return DATA() + "/applications"; }
const char *SYS_DESKTOP = "/usr/share/applications/org.delayos.delaystrap.desktop";
const char *HERE = "/usr/share/delayos/apps/delaystrap";

// ---- Python-like helpers
std::string pct(std::string t, const std::string &a) {           // "…%s…" % a
    auto i = t.find("%s");
    if (i == std::string::npos) i = t.find("%d");
    if (i != std::string::npos) t.replace(i, 2, a);
    return t;
}
std::string pct2(std::string t, const std::string &a, const std::string &b) { return pct(pct(std::move(t), a), b); }
std::string oserr(int e, const std::string &path = "") {          // str(OSError)
    std::string s = "[Errno " + std::to_string(e) + "] " + strerror(e);
    if (!path.empty()) s += ": '" + path + "'";
    return s;
}
bool isword(char c) { return isalnum((unsigned char)c) || c == '_'; }
bool all_digits(const std::string &s) { return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; }); }
// first n code points of UTF-8 text
std::string u8prefix(const std::string &s, size_t n) {
    size_t i = 0, cp = 0;
    while (i < s.size() && cp < n) {
        unsigned char c = s[i];
        i += c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        cp++;
    }
    return s.substr(0, std::min(i, s.size()));
}
std::string u8tail(const std::string &s, size_t bytes) {         // the last `bytes` bytes, starting on a whole character
    if (s.size() <= bytes) return s;
    size_t i = s.size() - bytes;
    while (i < s.size() && ((unsigned char)s[i] & 0xC0) == 0x80) i++;
    return s.substr(i);
}
std::string repl_nl(std::string s) { std::replace(s.begin(), s.end(), '\n', ' '); return s; }
std::string drop_nl(std::string s) { s.erase(std::remove(s.begin(), s.end(), '\n'), s.end()); return s; }
bool mtime_of(const std::string &p, double &t) {
    struct stat st;
    if (stat(p.c_str(), &st) != 0) return false;
    t = st.st_mtim.tv_sec + st.st_mtim.tv_nsec / 1e9;
    return true;
}
// shutil.copy2: content, mode and times
bool copy2(const std::string &src, const std::string &dst, int *err = nullptr) {
    std::string data;
    struct stat st;
    if (stat(src.c_str(), &st) != 0 || !sk::read_file(src, data, 1u << 30)) { if (err) *err = errno ? errno : EIO; return false; }
    int fd = open(dst.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, st.st_mode & 07777);
    if (fd < 0) { if (err) *err = errno; return false; }
    size_t off = 0;
    while (off < data.size()) {
        ssize_t n = write(fd, data.data() + off, data.size() - off);
        if (n <= 0) { if (err) *err = errno; close(fd); return false; }
        off += n;
    }
    fchmod(fd, st.st_mode & 07777);
    struct timespec ts[2] = {st.st_atim, st.st_mtim};
    futimens(fd, ts);
    close(fd);
    return true;
}
// open(w) + write + fsync + close (no rename)
bool write_plain(const std::string &p, const std::string &data, bool sync = false, int *err = nullptr) {
    int fd = open(p.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) { if (err) *err = errno; return false; }
    size_t off = 0;
    while (off < data.size()) {
        ssize_t n = write(fd, data.data() + off, data.size() - off);
        if (n <= 0) { if (err) *err = errno; close(fd); return false; }
        off += n;
    }
    if (sync) fsync(fd);
    close(fd);
    return true;
}
// tmp next to it + rename (os.replace)
bool write_replace(const std::string &p, const std::string &tmp, const std::string &data, bool sync = false, int *err = nullptr) {
    if (!write_plain(tmp, data, sync, err)) return false;
    if (rename(tmp.c_str(), p.c_str()) != 0) { if (err) *err = errno; return false; }
    return true;
}
bool makedirs(const std::string &d, int *err = nullptr) {
    if (sk::mkdirs(d)) return true;
    if (err) *err = errno ? errno : EACCES;
    return false;
}

// ---- Python's repr(float)
std::string py_float(double d) {
    if (std::isnan(d)) return "NaN";
    if (std::isinf(d)) return d < 0 ? "-Infinity" : "Infinity";
    if (d == 0) return std::signbit(d) ? "-0.0" : "0.0";
    char b[40];
    int p = 1;
    for (; p <= 17; p++) {
        snprintf(b, sizeof b, "%.*e", p - 1, d);
        if (strtod(b, nullptr) == d) break;
    }
    // b = [-]D.DDDe±XX
    std::string s = b, sign;
    if (s[0] == '-') { sign = "-"; s.erase(0, 1); }
    auto e = s.find('e');
    int ex = atoi(s.c_str() + e + 1);
    std::string dig;
    for (size_t i = 0; i < e; i++) if (s[i] != '.') dig += s[i];
    while (dig.size() > 1 && dig.back() == '0') dig.pop_back();
    std::string out;
    if (ex >= -4 && ex < 16) {
        if (ex >= 0) {
            std::string ip = dig.substr(0, std::min(dig.size(), (size_t)ex + 1));
            while ((int)ip.size() < ex + 1) ip += '0';
            std::string fp = (int)dig.size() > ex + 1 ? dig.substr(ex + 1) : "0";
            out = ip + "." + fp;
        } else {
            out = "0." + std::string(-ex - 1, '0') + dig;
        }
    } else {
        out = dig.substr(0, 1);
        if (dig.size() > 1) out += "." + dig.substr(1);
        char eb[8];
        snprintf(eb, sizeof eb, "e%c%02d", ex < 0 ? '-' : '+', std::abs(ex));
        out += eb;
    }
    return sign + out;
}
// str(x) of a JSON value as Python prints it
std::string py_str(const Json &j) {
    switch (j.type()) {
    case Json::Null: return "None";
    case Json::Bool: return j.b() ? "True" : "False";
    case Json::Int: return std::to_string(j.i());
    case Json::Num: return py_float(j.d());
    case Json::Str: return j.s();
    default: return pyjson(j);
    }
}
// float(str) as Python: surrounding blanks, inf, nan, 1e3
bool py_float_of(const Json &v, double &out) {
    if (v.type() == Json::Bool) { out = v.b() ? 1 : 0; return true; }
    if (v.is_num()) { out = v.d(); return true; }
    if (!v.is_str()) return false;
    std::string s = sk::strip(v.s());
    if (s.empty()) return false;
    s.erase(std::remove(s.begin(), s.end(), '_'), s.end());
    char *end = nullptr;
    errno = 0;
    out = strtod(s.c_str(), &end);
    return end && *end == 0;
}
// int(str) as Python (digits with an optional sign)
bool py_int_of(const std::string &v, long long &out) {
    std::string s = sk::strip(v);
    s.erase(std::remove(s.begin(), s.end(), '_'), s.end());
    if (s.empty()) return false;
    size_t i = (s[0] == '+' || s[0] == '-') ? 1 : 0;
    if (i >= s.size() || !std::all_of(s.begin() + i, s.end(), [](char c) { return c >= '0' && c <= '9'; })) return false;
    errno = 0;
    out = strtoll(s.c_str(), nullptr, 10);
    return errno == 0;
}

void dump_s(std::string &o, const std::string &s) {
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
void dump_py(std::string &o, const Json &j, int indent, bool sort, int level) {
    auto nl = [&](int lv) { if (indent >= 0) { o += '\n'; o.append((size_t)indent * lv, ' '); } };
    const char *sep = indent >= 0 ? "," : ", ";
    switch (j.type()) {
    case Json::Null: o += "null"; break;
    case Json::Bool: o += j.b() ? "true" : "false"; break;
    case Json::Int: o += std::to_string(j.i()); break;
    case Json::Num: o += py_float(j.d()); break;
    case Json::Str: dump_s(o, j.s()); break;
    case Json::Arr:
        if (j.items().empty()) { o += "[]"; break; }
        o += '[';
        for (size_t i = 0; i < j.items().size(); i++) {
            if (i) o += sep;
            nl(level + 1);
            dump_py(o, j.items()[i], indent, sort, level + 1);
        }
        nl(level);
        o += ']';
        break;
    case Json::Obj: {
        if (j.fields().empty()) { o += "{}"; break; }
        std::vector<const std::pair<std::string, Json> *> f;
        for (auto &kv : j.fields()) f.push_back(&kv);
        if (sort) std::stable_sort(f.begin(), f.end(), [](auto *a, auto *b) { return a->first < b->first; });
        o += '{';
        for (size_t i = 0; i < f.size(); i++) {
            if (i) o += sep;
            nl(level + 1);
            dump_s(o, f[i]->first);
            o += ": ";
            dump_py(o, f[i]->second, indent, sort, level + 1);
        }
        nl(level);
        o += '}';
        break;
    }
    }
}

Json load_json(const std::string &path, bool *ok) {
    std::string t;
    if (!sk::read_file(path, t)) { if (ok) *ok = false; return {}; }
    if (sk::starts(t, "\xEF\xBB\xBF")) t.erase(0, 3);
    return Json::parse(t, ok);
}

// ---- Sober's documented keys (dsback.SOBER_DEFAULTS, same order)
const std::vector<std::pair<const char *, Json>> &DEFAULTS() {
    static const std::vector<std::pair<const char *, Json>> d = {
        {"allow_gamepad_permission", false}, {"close_on_leave", false}, {"discord_rpc_enabled", false},
        {"discord_rpc_show_join_button", false}, {"enable_gamemode", true}, {"enable_hidpi", false},
        {"enable_mobile_home_screen", false}, {"graphics_optimization_mode", "balanced"},
        {"server_location_indicator_enabled", false}, {"touch_mode", "off"}, {"use_console_experience", false},
        {"use_libsecret", false}, {"use_opengl", false}};
    return d;
}
const Json *default_of(const std::string &k) {
    for (auto &kv : DEFAULTS()) if (k == kv.first) return &kv.second;
    return nullptr;
}
const std::map<std::string, std::vector<std::string>> CHOICES = {
    {"graphics_optimization_mode", {"performance", "balanced", "quality"}}, {"touch_mode", {"off", "on", "fake-off"}}};

struct Flag { const char *name, *type; int min, max; const char *desc; };
const std::vector<Flag> &FFLAGS() {
    static const std::vector<Flag> f = {
        {"DFIntCSGLevelOfDetailSwitchingDistance", "int", 0, 1000, "CSG 모델 LOD 전환 거리(스터드)"},
        {"DFIntCSGLevelOfDetailSwitchingDistanceL12", "int", 0, 1000, "CSG LOD 거리, 그래픽 1→2단계"},
        {"DFIntCSGLevelOfDetailSwitchingDistanceL23", "int", 0, 1000, "CSG LOD 거리, 그래픽 2→3단계"},
        {"DFIntCSGLevelOfDetailSwitchingDistanceL34", "int", 0, 1000, "CSG LOD 거리, 그래픽 3→4단계"},
        {"DFFlagTextureQualityOverrideEnabled", "bool", 0, 1, "텍스처 품질 강제 사용"},
        {"DFIntTextureQualityOverride", "int", 0, 3, "텍스처 품질 0~3 (위 항목이 켜져 있어야 함)"},
        {"FIntDebugForceMSAASamples", "int", 1, 4, "MSAA 샘플 수 1, 2, 4 (1 = 안티앨리어싱 끔)"},
        {"FFlagDebugSkyGray", "bool", 0, 1, "하늘을 회색으로(별 없음)"},
        {"DFFlagDebugPauseVoxelizer", "bool", 0, 1, "복셀 조명 끔"},
        {"DFIntDebugFRMQualityLevelOverride", "int", 0, 21, "그래픽 품질 단계 강제 0~21 (시야 거리 포함)"},
        {"FIntFRMMaxGrassDistance", "int", 0, 1000, "풀 최대 거리(스터드)"},
        {"FIntFRMMinGrassDistance", "int", 0, 1000, "풀 최소 거리(스터드)"},
        {"FFlagDebugGraphicsPreferVulkan", "bool", 0, 1, "Vulkan 우선"},
        {"FFlagDebugGraphicsPreferOpenGL", "bool", 0, 1, "OpenGL 우선"},
        {"FIntGrassMovementReducedMotionFactor", "int", 0, 100, "풀 흔들림 줄이기"}};
    return f;
}
const Flag *flag_spec(const std::string &n) {
    for (auto &f : FFLAGS()) if (n == f.name) return &f;
    return nullptr;
}
bool allowed(const std::string &n) {
    return flag_spec(n) || n == "FFlagHandleAltEnterFullscreenManually" || n == "DFFlagDisableDPIScale" ||
           n == "FFlagDebugGraphicsPreferD3D11";
}

struct Preset { std::vector<std::pair<const char *, Json>> sober, fflags, opts; };
const std::map<std::string, Preset> &PRESETS() {
    static const std::map<std::string, Preset> p = {
        {"latency", {{{"use_opengl", false}, {"enable_gamemode", true}, {"graphics_optimization_mode", "performance"}},
                     {{"FIntDebugForceMSAASamples", 1}, {"FIntFRMMaxGrassDistance", 0}, {"FIntFRMMinGrassDistance", 0}},
                     {{"vsync", "0"}}}},
        {"balanced", {{{"use_opengl", false}, {"enable_gamemode", true}, {"graphics_optimization_mode", "balanced"}},
                      {{"FIntDebugForceMSAASamples", nullptr}, {"FIntFRMMaxGrassDistance", nullptr}, {"FIntFRMMinGrassDistance", nullptr}},
                      {{"vsync", "0"}}}},
        {"potato", {{{"use_opengl", false}, {"enable_gamemode", true}, {"graphics_optimization_mode", "performance"}},
                    {{"FIntDebugForceMSAASamples", 1}, {"FIntFRMMaxGrassDistance", 0}, {"FIntFRMMinGrassDistance", 0},
                     {"DFIntDebugFRMQualityLevelOverride", 1}, {"DFFlagTextureQualityOverrideEnabled", true},
                     {"DFIntTextureQualityOverride", 0}, {"DFIntCSGLevelOfDetailSwitchingDistance", 0},
                     {"DFFlagDebugPauseVoxelizer", true}},
                    {{"vsync", "0"}}}},
        {"quality", {{{"use_opengl", false}, {"enable_gamemode", true}, {"graphics_optimization_mode", "quality"}},
                     {{"FIntDebugForceMSAASamples", 4}, {"FIntFRMMaxGrassDistance", nullptr}, {"FIntFRMMinGrassDistance", nullptr}},
                     {{"vsync", "1"}}}}};
    return p;
}
const std::vector<std::pair<const char *, const char *>> OPT_DEFAULTS = {
    {"vsync", "0"}, {"gamescope", "0"}, {"close", "1"}, {"preset", "latency"}, {"cpus", ""}, {"mem", ""},
    {"kill", "0"}, {"nvframes", "1"}, {"nvthreaded", ""}, {"notify", "1"},
    {"history", "1"}, {"notify_join", "0"}, {"history_names", "1"}, {"mangohud", "0"}, {"xwayland", "0"}};
bool opt_known(const std::string &k) {
    for (auto &kv : OPT_DEFAULTS) if (k == kv.first) return true;
    return false;
}
bool switch_opt(const std::string &k) {
    return k == "history" || k == "notify_join" || k == "history_names" || k == "mangohud" || k == "xwayland";
}

std::map<std::string, std::string> hwenv() {
    std::map<std::string, std::string> d;
    for (auto &line : sk::lines(sk::read_file("/run/delay/hwtier.env"))) {
        std::string l = sk::strip(line);
        auto e = l.find('=');
        if (e == std::string::npos) continue;
        std::string k = l.substr(0, e), v = sk::strip(l.substr(e + 1));
        bool cased = false, upper = true;
        for (char c : k) { if (islower((unsigned char)c)) upper = false; if (isalpha((unsigned char)c)) cased = true; }
        if (!cased || !upper) continue;
        while (!v.empty() && (v.front() == '"' || v.front() == '\'')) v.erase(0, 1);
        while (!v.empty() && (v.back() == '"' || v.back() == '\'')) v.pop_back();
        d[k] = v;
    }
    return d;
}

// ---- config.json
// Sober's // header lines are comments; (dict, "") or ({}, reason)
bool parse_cfg(const std::string &text, Json &out) {
    std::string body;
    for (auto &line : sk::lines(text)) {
        size_t i = 0;
        while (i < line.size() && isspace((unsigned char)line[i])) i++;
        if (line.compare(i, 2, "//") == 0) continue;
        body += line;
        body += '\n';
    }
    bool ok = false;
    out = Json::parse(body, &ok);
    return ok;
}
Json read_cfg(std::string &err) {
    err.clear();
    std::string text;
    if (!sk::read_file(CFG(), text)) {
        if (errno == ENOENT || !sk::exists(CFG())) return Json::obj();
        err = pct(tr("Sober 설정 파일을 읽을 수 없습니다(%s). 파일은 그대로 두었습니다."), "OSError");
        return Json::obj();
    }
    Json d;
    if (!parse_cfg(text, d)) {
        err = pct(tr("Sober 설정 파일을 읽을 수 없습니다(%s). 파일은 그대로 두었습니다."), "JSONDecodeError");
        return Json::obj();
    }
    if (!d.is_obj()) { err = tr("Sober 설정 파일 형식이 예상과 다릅니다. 파일은 그대로 두었습니다."); return Json::obj(); }
    return d;
}
Json cfg_view(const Json &cfg) {
    Json v = Json::obj();
    for (auto &[k, def] : DEFAULTS()) {
        const Json &c = cfg[k];
        v.set(k, cfg.has(k) && c.type() == def.type() ? c : def);
    }
    return v;
}
std::set<std::string> manifest(const Json &ff) {
    bool ok = false;
    Json d = load_json(MANIFEST(), &ok);
    if (ok && d.is_obj() && d["flags"].is_arr()) {
        std::set<std::string> s;
        for (auto &n : d["flags"].items()) if (n.is_str()) s.insert(n.s());
        return s;
    }
    std::set<std::string> s;
    for (auto &kv : ff.fields()) s.insert(kv.first);
    return s;
}
void save_manifest(const std::set<std::string> &names) {
    if (!sk::mkdirs(STATE_DIR())) return;
    Json a = Json::arr();
    for (auto &n : names) a.push(n);
    write_replace(MANIFEST(), MANIFEST() + ".tmp", pyjson(Json::obj({{"flags", a}})));
}
Json fflag_view(const Json &cfg) {
    Json out = Json::arr();
    const Json &ff = cfg["fflags"];
    if (!ff.is_obj()) return out;
    auto man = manifest(ff);
    std::vector<std::string> names;
    for (auto &kv : ff.fields()) names.push_back(kv.first);
    std::sort(names.begin(), names.end());
    for (auto &k : names) {
        const Json &v = ff[k];
        bool simple = v.type() == Json::Bool || v.is_num() || v.is_str();
        out.push(Json::obj({{"name", k}, {"value", simple ? v : Json(pyjson(v))}, {"known", allowed(k)}, {"managed", man.count(k) > 0}}));
    }
    return out;
}
bool flag_name_ok(const std::string &n) {
    if (n.empty() || n.size() > 120) return false;
    bool alnum = false;
    for (char c : n) {
        if (c == '_') continue;
        if (!isalnum((unsigned char)c)) return false;
        alnum = true;
    }
    return alnum;
}
bool write_cfg(const Json &data, int &err) {
    std::string dir = sk::dirname(CFG());
    if (!makedirs(dir, &err)) return false;
    std::string head;
    std::string cur;
    bool have = sk::read_file(CFG(), cur);
    if (have) {
        size_t p = 0;
        while (p < cur.size()) {
            size_t e = cur.find('\n', p);
            std::string line = cur.substr(p, e == std::string::npos ? std::string::npos : e - p);
            size_t i = 0;
            while (i < line.size() && isspace((unsigned char)line[i])) i++;
            if (line.compare(i, 2, "//") != 0) break;
            head += line + "\n";
            if (e == std::string::npos) break;
            p = e + 1;
        }
    }
    if (sk::exists(CFG())) {
        std::string orig = CFG() + ".delayos-orig";
        if (!sk::exists(orig) && !copy2(CFG(), orig, &err)) return false;
        if (!copy2(CFG(), CFG() + ".delayos-bak", &err)) return false;
    }
    std::string out = head + pyjson(data, 4, true) + "\n";
    return write_replace(CFG(), CFG() + ".delayos-tmp", out, true, &err);
}
// fn changes the config in place
Json modify_locked(const std::function<void(Json &)> &fn) {
    std::string err;
    Json cfg = read_cfg(err);
    if (!err.empty()) return Json::obj({{"ok", false}, {"error", err}});
    if (cfg.size() == 0) {
        cfg = Json::obj();
        for (auto &[k, v] : DEFAULTS()) cfg.set(k, v);
        cfg.set("fflags", Json::obj());
    }
    fn(cfg);
    int dropped = 0;
    if (Json *ff = cfg.find("fflags"); ff && ff->is_obj()) {
        std::vector<std::string> bad;
        for (auto &kv : ff->fields()) if (!allowed(kv.first)) bad.push_back(kv.first);
        for (auto &n : bad) ff->erase(n);
        dropped = (int)bad.size();
    }
    int e = 0;
    if (!write_cfg(cfg, e)) return Json::obj({{"ok", false}, {"error", pct(tr("저장하지 못했습니다: %s"), oserr(e))}});
    return Json::obj({{"ok", true}, {"dropped", dropped}});
}
Json modify(const std::function<void(Json &)> &fn) {
    std::lock_guard<std::mutex> g(LOCK);
    return modify_locked(fn);
}
// fn(flags, manifest, whole config)
Json modify_flags(const std::function<void(Json &, std::set<std::string> &, Json &)> &fn) {
    std::set<std::string> man;
    std::set<std::string> names;
    std::lock_guard<std::mutex> g(LOCK);
    Json r = modify_locked([&](Json &cfg) {
        // a copy: fn may add keys to cfg, which moves its fields (a pointer into them would go stale)
        Json ff = cfg["fflags"].is_obj() ? cfg["fflags"] : Json::obj();
        man = manifest(ff);
        fn(ff, man, cfg);
        // (modify_locked drops the names that are not allowlisted after this: the manifest keeps only allowed ones)
        for (auto &kv : ff.fields()) if (allowed(kv.first)) names.insert(kv.first);
        cfg.set("fflags", ff);
    });
    if (r["ok"].b()) {
        std::set<std::string> keep;
        for (auto &n : man) if (names.count(n)) keep.insert(n);
        save_manifest(keep);
    }
    return r;
}
// _coerce_flag: false when the value does not fit
bool coerce_flag(const std::string &name, const Json &value, Json &out) {
    if (!allowed(name)) return false;
    const Flag *sp = flag_spec(name);
    std::string type = sp ? sp->type : "bool";
    if (type == "bool") {
        if (value.type() == Json::Bool) { out = value; return true; }
        std::string s = sk::lower(sk::strip(py_str(value)));
        out = Json(s == "1" || s == "true" || s == "on");
        return true;
    }
    double d;
    if (!py_float_of(value, d) || !std::isfinite(d)) return false;
    double t = std::trunc(d);
    if (std::fabs(t) > 9.0e18) return false;
    long long n = (long long)t;
    n = std::max<long long>(sp->min, std::min<long long>(sp->max, n));
    out = Json(n);
    return true;
}
Json opts_obj(const std::map<std::string, std::string> &o) {
    Json j = Json::obj();
    for (auto &[k, def] : OPT_DEFAULTS) {
        auto it = o.find(k);
        j.set(k, it == o.end() ? std::string(def) : it->second);
    }
    return j;
}
std::map<std::string, std::string> opts_map() {
    std::map<std::string, std::string> o;
    for (auto &[k, v] : OPT_DEFAULTS) o[k] = v;
    std::string t;
    if (sk::read_file(OPTS(), t)) {
        for (auto &line : sk::lines(t)) {
            std::string l = sk::strip(line);
            auto e = l.find('=');
            if (e == std::string::npos) continue;
            std::string k = l.substr(0, e);
            if (opt_known(k)) o[k] = l.substr(e + 1);
        }
    }
    return o;
}
Json write_opts(const std::map<std::string, std::string> &o) {
    makedirs(CONF());
    std::string out = "# DelayOS 로블록스 실행 옵션 (delaystrap). vsync=0|1 gamescope=0|1 close=0|1 preset=latency|balanced|quality\n";
    for (auto &[k, def] : OPT_DEFAULTS) {
        auto it = o.find(k);
        std::string v = it == o.end() ? def : it->second, clean;
        for (char c : v) if ((unsigned char)c < 0x80 && (isalnum((unsigned char)c) || c == '-' || c == '_' || c == ',')) clean += c;
        out += std::string(k) + "=" + clean + "\n";
    }
    write_replace(OPTS(), OPTS() + ".tmp", out);
    return sk::ok();
}
std::string potato_mem() {
    auto hw = hwenv();
    long long mb;
    if (all_digits(hw["RAM_MB"])) mb = atoll(hw["RAM_MB"].c_str());
    else mb = (long long)sysconf(_SC_PAGESIZE) * sysconf(_SC_PHYS_PAGES) / (1 << 20);
    return std::to_string(std::max(2LL, mb / 2048));
}
bool opt_ok(const std::string &key, const std::string &v) {
    if (switch_opt(key)) return v == "0" || (v == "1" && (key != "mangohud" || mangohud_info()["available"].b()));
    if (v.empty()) return true;
    for (char c : v) if ((unsigned char)c >= 0x80) return false;
    if (key == "mem") return all_digits(v) && atoll(v.c_str()) >= 1 && v.size() < 18;
    if (key == "cpus") {
        long n = sysconf(_SC_NPROCESSORS_ONLN);
        if (n < 1) n = 1;
        for (auto &part : sk::split(v, ',')) {
            auto d = part.find('-');
            std::string a = part.substr(0, d), b = d == std::string::npos ? "" : part.substr(d + 1);
            if (!all_digits(a) || (!b.empty() && !all_digits(b)) || a.size() > 9 || b.size() > 9) return false;
            long ai = atol(a.c_str()), bi = b.empty() ? ai : atol(b.c_str());
            if (bi < ai || bi >= n) return false;
        }
    }
    return true;
}

// ---- ui.json
const std::vector<std::pair<const char *, Json>> &UI_DEFAULTS() {
    static const std::vector<std::pair<const char *, Json>> d = {
        {"setupDone", false}, {"snow", false}, {"glow", false}, {"smooth", false}, {"bg", ""}, {"bgOpacity", 1.0},
        {"bgDim", 0.0}, {"bgEverywhere", false}, {"theme", "system"}, {"zoom", 100}};
    return d;
}
bool ui_known(const std::string &k) {
    for (auto &kv : UI_DEFAULTS()) if (k == kv.first) return true;
    return false;
}
Json ui_set_locked(const std::string &key, const Json &value) {
    Json u = ui_get();
    u.set(key, value);
    makedirs(CONF());
    write_replace(UI(), UI() + ".tmp", pyjson(u));
    return sk::ok();
}

// ---- shortcuts
struct Sc { const char *id, *name, *icon, *exec; };
const std::vector<Sc> SHORTCUTS = {
    {"main", "로블록스", "delayos-delaystrap", "/usr/bin/delaystrap"},
    {"play", "Roblox 실행", "delayos-delaystrap", "/usr/share/delayos/apps/delaystrap/launch --play"},
    {"settings", "로블록스 설정", "delayos-settings", "/usr/bin/delaystrap --settings"}};
const Sc *sc_of(const std::string &id) {
    for (auto &s : SHORTCUTS) if (id == s.id) return &s;
    return nullptr;
}
std::string desktop_dir() {
    for (auto &line : sk::lines(sk::read_file(HOME() + "/.config/user-dirs.dirs"))) {
        if (!sk::starts(line, "XDG_DESKTOP_DIR=")) continue;
        std::string v = sk::strip(line.substr(16));
        while (!v.empty() && v.front() == '"') v.erase(0, 1);
        while (!v.empty() && v.back() == '"') v.pop_back();
        v = sk::replace_all(sk::replace_all(v, "${HOME}", HOME()), "$HOME", HOME());
        return v;
    }
    return HOME() + "/Desktop";
}
bool read_entry(const std::string &path, std::map<std::string, std::string> &d) {
    std::string t;
    if (!sk::read_file(path, t)) return false;
    for (auto &line : sk::split(t, '\n')) {
        auto e = line.find('=');
        if (e == std::string::npos) continue;
        std::string k = line.substr(0, e);
        if (!d.count(k)) d[k] = line.substr(e + 1);
    }
    return true;
}

// ---- games
std::string digits(const std::string &s0) {
    std::string s = sk::strip(s0);
    return all_digits(s) && s.size() < 20 ? s : "";
}
void save_games(const Json &lst) {
    makedirs(CONF());
    Json a = Json::arr();
    for (size_t i = 0; i < lst.size() && i < 100; i++) a.push(lst[i]);
    write_replace(GAMES(), GAMES() + ".tmp", pyjson(a));
}
std::string default_name(const std::string &place, const std::string &uri) {
    if (sk::contains(uri, "share_links")) {
        std::string code;
        auto i = uri.find("code=");
        if (i != std::string::npos) code = uri.substr(i + 5, uri.find('&', i + 5) - (i + 5));
        return tr("비공개 서버") + (code.empty() ? "" : " " + u8prefix(code, 6));
    }
    if (sk::contains(uri, "gameInstanceId=")) return pct(tr("게임 %s (서버 지정)"), digits(place));
    return pct(tr("게임 %s"), digits(place));
}

// ---- disk usage (os.walk + lstat)
long long g_du;
int du_cb(const char *, const struct stat *st, int flag, struct FTW *) {
    if (flag == FTW_F || flag == FTW_SL || flag == FTW_SLN) g_du += st->st_size;
    return 0;
}
std::mutex DU_LOCK;
long long du(const std::string &path) {
    std::lock_guard<std::mutex> g(DU_LOCK);
    g_du = 0;
    nftw(path.c_str(), du_cb, 32, FTW_PHYS);
    return g_du;
}
std::vector<std::pair<std::string, struct stat>> files_under(const std::string &root) {
    static thread_local std::vector<std::pair<std::string, struct stat>> *acc;
    std::vector<std::pair<std::string, struct stat>> out;
    acc = &out;
    nftw(root.c_str(), [](const char *p, const struct stat *st, int flag, struct FTW *) {
        if (flag == FTW_F || flag == FTW_SL || flag == FTW_SLN) acc->emplace_back(p, *st);
        return 0;
    }, 32, FTW_PHYS);
    return out;
}

// ---- GlobalBasicSettings: <type name="X">value</type>
struct Prop { std::string type, name, raw; size_t vstart, vend; };
std::vector<Prop> gbs_props(const std::string &t) {
    static const char *TYPES[] = {"int64", "int", "bool", "float", "double", "string", "token"};
    std::vector<Prop> out;
    size_t i = 0;
    while ((i = t.find('<', i)) != std::string::npos) {
        size_t start = i;
        i++;
        const char *ty = nullptr;
        for (auto *cand : TYPES) {
            size_t n = strlen(cand);
            if (t.compare(i, n, cand) == 0 && i + n < t.size() && isspace((unsigned char)t[i + n])) { ty = cand; break; }
        }
        if (!ty) continue;
        size_t p = i + strlen(ty);
        while (p < t.size() && isspace((unsigned char)t[p])) p++;
        if (t.compare(p, 6, "name=\"") != 0) continue;
        p += 6;
        size_t ns = p;
        while (p < t.size() && (isalnum((unsigned char)t[p]) || t[p] == '_')) p++;
        if (p == ns || t.compare(p, 2, "\">") != 0) continue;
        std::string name = t.substr(ns, p - ns);
        p += 2;
        size_t vs = p;
        while (p < t.size() && t[p] != '<') p++;
        std::string close = std::string("</") + ty + ">";
        if (t.compare(p, close.size(), close) != 0) continue;
        out.push_back({ty, name, t.substr(vs, p - vs), vs, p});
        i = p + close.size();
        (void)start;
    }
    return out;
}
std::string html_unescape(const std::string &s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] != '&') { o += s[i]; continue; }
        auto e = s.find(';', i);
        if (e == std::string::npos || e - i > 10) { o += s[i]; continue; }
        std::string ent = s.substr(i + 1, e - i - 1);
        std::string rep;
        if (ent == "amp") rep = "&";
        else if (ent == "lt") rep = "<";
        else if (ent == "gt") rep = ">";
        else if (ent == "quot") rep = "\"";
        else if (ent == "apos" || ent == "#39") rep = "'";
        else if (ent.size() > 1 && ent[0] == '#') {
            unsigned long cp = ent[1] == 'x' || ent[1] == 'X' ? strtoul(ent.c_str() + 2, nullptr, 16) : strtoul(ent.c_str() + 1, nullptr, 10);
            if (cp > 0 && cp < 0x110000) {
                if (cp < 0x80) rep += (char)cp;
                else if (cp < 0x800) { rep += (char)(0xC0 | cp >> 6); rep += (char)(0x80 | (cp & 0x3F)); }
                else if (cp < 0x10000) { rep += (char)(0xE0 | cp >> 12); rep += (char)(0x80 | ((cp >> 6) & 0x3F)); rep += (char)(0x80 | (cp & 0x3F)); }
                else { rep += (char)(0xF0 | cp >> 18); rep += (char)(0x80 | ((cp >> 12) & 0x3F)); rep += (char)(0x80 | ((cp >> 6) & 0x3F)); rep += (char)(0x80 | (cp & 0x3F)); }
            }
        }
        if (rep.empty()) { o += s[i]; continue; }
        o += rep;
        i = e;
    }
    return o;
}
struct Known { const char *name, *type; double min, max; const char *min_s, *max_s; const char *hint; };
const std::vector<Known> GBS_KNOWN = {
    {"FramerateCap", "int", -1, 100000, "-1", "100000", "최대 프레임 속도 (0 또는 -1 = 제한 없음)"},
    {"GraphicsQualityLevel", "int", 1, 21, "1", "21", "그래픽 품질 단계 1~21"},
    {"MasterVolume", "float", 0, 1, "0", "1", "전체 소리 크기 0~1"},
    {"MouseSensitivity", "float", 0.01, 10, "0.01", "10", "마우스 감도"}};
const Known *gbs_known(const std::string &n) {
    for (auto &k : GBS_KNOWN) if (n == k.name) return &k;
    return nullptr;
}
// _gbs_fmt; false = ValueError
bool gbs_fmt(const std::string &typ, const std::string &value0, std::string &out) {
    std::string value = sk::strip(value0);
    if (typ == "int" || typ == "int64") {
        double d;
        if (!py_float_of(Json(value), d) || !std::isfinite(d) || std::fabs(d) > 9.0e18) return false;
        out = std::to_string((long long)std::trunc(d));
        return true;
    }
    if (typ == "float" || typ == "double") {
        double d;
        if (!py_float_of(Json(value), d) || !std::isfinite(d)) return false;
        char b[64];
        snprintf(b, sizeof b, "%.6f", d);
        out = py_float(strtod(b, nullptr));
        return true;
    }
    if (typ == "bool") {
        std::string l = sk::lower(value);
        if (l == "1" || l == "true" || l == "on" || l == "yes") { out = "true"; return true; }
        if (l == "0" || l == "false" || l == "off" || l == "no") { out = "false"; return true; }
        return false;
    }
    if (typ == "token") {
        long long n;
        if (!py_int_of(value, n)) return false;
        out = std::to_string(n);
        return true;
    }
    out.clear();
    for (char c : value) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else out += c;
    }
    return true;
}

std::string sober_runtime(const std::string &d) {
    for (auto &line : sk::lines(sk::read_file(d + "/current/active/metadata"))) {
        if (!sk::starts(line, "runtime=")) continue;
        std::string l = sk::strip(line);
        std::string br = l.substr(l.rfind('/') + 1);
        std::string t;
        for (char c : br) if (c != '.') t += c;
        bool ok = !br.empty() && !t.empty() && std::all_of(t.begin(), t.end(), [](char c) { return (unsigned char)c < 0x80 && isalnum((unsigned char)c); });
        return ok ? br : "";
    }
    return "";
}

// ---- NVIDIA flatpak GL extension
struct Nv { std::string ver, ext; bool have; };
bool nv_ext(Nv &nv) {
    std::string t;
    if (!sk::read_file("/proc/driver/nvidia/version", t)) return false;
    std::string first = t.substr(0, t.find('\n'));
    auto m = first.rfind("Module");
    std::string s = m == std::string::npos ? first : first.substr(m + 6);
    // \b(\d+\.\d+(?:\.\d+)?)\b
    std::string ver;
    for (size_t i = 0; i < s.size() && ver.empty(); i++) {
        if (!isdigit((unsigned char)s[i]) || (i && isword(s[i - 1]))) continue;
        auto run = [&](size_t p) { while (p < s.size() && isdigit((unsigned char)s[p])) p++; return p; };
        size_t a = run(i);
        if (a >= s.size() || s[a] != '.' || a + 1 >= s.size() || !isdigit((unsigned char)s[a + 1])) continue;
        size_t b = run(a + 1);
        size_t c = b;
        if (b + 1 < s.size() && s[b] == '.' && isdigit((unsigned char)s[b + 1])) c = run(b + 1);
        if (c == s.size() || !isword(s[c])) ver = s.substr(i, c - i);
        else if (b == s.size() || !isword(s[b])) ver = s.substr(i, b - i);
    }
    if (ver.empty()) return false;
    nv.ver = ver;
    nv.ext = "org.freedesktop.Platform.GL.nvidia-" + sk::replace_all(ver, ".", "-");
    auto r = sk::sh({"flatpak", "list", "--runtime", "--columns=application"}, 20);
    auto ids = sk::split_ws(r.rc == 127 ? "" : r.out);
    nv.have = std::find(ids.begin(), ids.end(), nv.ext) != ids.end();
    return true;
}
// (status, server or error text) as dsback._http
std::pair<int, std::string> http(const std::string &url) {
    auto r = sk::sh({"curl", "-sS", "-L", "-o", "/dev/null", "-m", "8", "-A", "Mozilla/5.0 (X11; Linux x86_64) DelayStrap",
                     "-D", "-", "-w", "\nDSCODE:%{http_code}\n", url}, 12, {}, nullptr, true);
    int code = 0;
    std::string server, errline;
    for (auto &line : sk::lines(r.out)) {
        std::string l = sk::strip(line);
        if (sk::starts(l, "DSCODE:")) code = atoi(l.c_str() + 7);
        else if (sk::starts(sk::lower(l), "server:")) server = sk::lower(sk::strip(l.substr(7)));
        else if (sk::starts(l, "curl: (")) { auto p = l.find(") "); errline = p == std::string::npos ? l : l.substr(p + 2); }
    }
    if (r.rc == 127 && code == 0) errline = errline.empty() ? "curl" : errline;
    if (code == 0) return {0, u8prefix(errline, 80)};
    if (code >= 400) return {code, server};
    return {code, ""};
}

// ---- watch.py history.json
std::string clean_text(const std::string &s, size_t n) {
    std::string o;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        size_t len = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        uint32_t cp = c;
        if (len == 2 && i + 1 < s.size()) cp = ((c & 0x1F) << 6) | (s[i + 1] & 0x3F);
        else if (len == 3 && i + 2 < s.size()) cp = ((c & 0x0F) << 12) | ((s[i + 1] & 0x3F) << 6) | (s[i + 2] & 0x3F);
        bool bad = cp < 0x20 || cp == 0x7F || (cp >= 0x80 && cp < 0xA0) || (cp >= 0x200B && cp <= 0x200F) ||
                   cp == 0x2028 || cp == 0x2029 || (cp >= 0x202A && cp <= 0x202E) || (cp >= 0x2060 && cp <= 0x206F) || cp == 0xFEFF;
        if (!bad) o.append(s, i, len);
        i += len;
    }
    return u8prefix(sk::strip(o), n);
}
std::string hist_digits(const Json &v) {
    std::string s = v.is_str() ? v.s() : v.type() == Json::Int ? std::to_string(v.i()) : "";
    return all_digits(s) && s.size() < 20 ? s : "";
}
long long hist_num(const Json &v) {
    if (v.type() != Json::Int && v.type() != Json::Num) return 0;
    double d = v.d();
    return d >= 0 && d < 9007199254740992.0 ? (long long)d : 0;
}
Json hist_load() {
    Json out = Json::arr();
    bool ok = false;
    Json d = load_json(HISTORY(), &ok);
    if (!ok || !d.is_arr()) return out;
    std::set<std::string> seen;
    for (auto &e : d.items()) {
        std::string place = e.is_obj() ? hist_digits(e["place"]) : "";
        if (place.empty() || seen.count(place)) continue;
        seen.insert(place);
        std::string job = e["job"].truthy() ? py_str(e["job"]) : "";
        std::string jt;
        for (char c : job) if (c != '-') jt += c;
        bool jok = job.size() <= 64 && !jt.empty() && std::all_of(jt.begin(), jt.end(), [](char c) { return (unsigned char)c < 0x80 && isalnum((unsigned char)c); });
        out.push(Json::obj({{"place", place}, {"name", clean_text(e["name"].truthy() ? py_str(e["name"]) : "", 80)},
                            {"first", hist_num(e["first"])}, {"last", hist_num(e["last"])}, {"secs", hist_num(e["secs"])},
                            {"count", hist_num(e["count"])}, {"job", jok ? job : ""}}));
        if (out.size() >= 30) break;
    }
    return out;
}
bool hist_change(const std::function<bool(Json &)> &fn) {
    if (!sk::mkdirs(STATE_DIR())) return false;
    int lk = open((HISTORY() + ".lock").c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (lk < 0) return false;
    flock(lk, LOCK_EX);
    Json lst = hist_load();
    bool ok = true;
    if (fn(lst)) {
        Json a = Json::arr();
        for (size_t i = 0; i < lst.size() && i < 30; i++) a.push(lst[i]);
        ok = write_replace(HISTORY(), HISTORY() + ".tmp", pyjson(a));
    }
    close(lk);
    return ok;
}
} // namespace

// =====================================================================================================
std::string pyjson(const Json &j, int indent, bool sort) {
    std::string o;
    dump_py(o, j, indent, sort, 0);
    return o;
}
std::string var_dir() { return VAR(); }
std::string cfg_path() { return CFG(); }
std::string logs_dir_path() { return LOGS(); }
std::string conf_dir() { return CONF(); }
std::string deploy_dir() {
    for (auto &d : {std::string("/var/lib/flatpak/app/") + APP, DATA() + "/flatpak/app/" + APP})
        if (sk::exists(d + "/current/active")) return d;
    return "";
}
std::string tier() {
    auto w = sk::split_ws(sk::read_file("/run/delay/hwtier"));
    if (!w.empty() && (w[0] == "high" || w[0] == "mid" || w[0] == "low" || w[0] == "potato")) return w[0];
    return "high";
}
static std::string version_of(const std::string &d) {
    for (auto *sub : {"files/share/metainfo", "files/share/appdata", "export/share/metainfo"}) {
        std::string txt;
        if (!sk::read_file(d + "/current/active/" + sub + "/" + APP + ".metainfo.xml", txt)) continue;
        auto i = txt.find("<release ");
        if (i == std::string::npos) return "";
        auto j = txt.find("version=\"", i);
        if (j == std::string::npos) return "";
        return txt.substr(j + 9, txt.find('"', j + 9) - (j + 9));
    }
    return "";
}

Json status() {
    if (sk::exists(MODS_STATE())) mods_cleanup();
    std::string d = deploy_dir(), err;
    Json cfg = read_cfg(err);
    Json known = Json::arr();
    for (auto &f : FFLAGS())
        known.push(Json::obj({{"name", f.name}, {"type", f.type}, {"min", f.min}, {"max", f.max}, {"desc", tr(f.desc)}}));
    return Json::obj({{"installed", !d.empty()}, {"system", sk::starts(d, "/var/")}, {"version", d.empty() ? "" : version_of(d)},
                      {"cfgExists", sk::exists(CFG())}, {"cfgError", err}, {"cfg", cfg_view(cfg)}, {"opts", read_opts()},
                      {"fflags", fflag_view(cfg)}, {"known", known}, {"logs", sk::is_dir(LOGS())}, {"cfgPath", CFG()},
                      {"presetApplied", sk::exists(STAMP())}, {"hasBackup", sk::exists(CFG() + ".delayos-bak")},
                      {"mangohud", mangohud_info(&d)}});
}

Json set_key(const std::string &key, const Json &value0) {
    const Json *def = default_of(key);
    if (!def) return Json::obj({{"ok", false}, {"error", "unknown key"}});
    Json value = value0;
    if (def->type() == Json::Bool) value = Json(value0.truthy());
    else if (auto it = CHOICES.find(key); it != CHOICES.end() &&
             (!value0.is_str() || std::find(it->second.begin(), it->second.end(), value0.s()) == it->second.end()))
        return Json::obj({{"ok", false}, {"error", "bad value"}});
    return modify([&](Json &cfg) { cfg.set(key, value); });
}

Json set_fflag(const std::string &name0, const Json &value) {
    std::string name = sk::strip(name0);
    if (!flag_name_ok(name)) return Json::obj({{"ok", false}, {"error", tr("이름이 올바르지 않습니다")}});
    if (!allowed(name)) return Json::obj({{"ok", false}, {"error", tr("Roblox 허용 목록에 없는 플래그입니다")}});
    Json v;
    if (!coerce_flag(name, value, v)) return Json::obj({{"ok", false}, {"error", tr("값이 올바르지 않습니다")}});
    Json r = modify_flags([&](Json &ff, std::set<std::string> &man, Json &) { ff.set(name, v); man.insert(name); });
    r.set("known", flag_spec(name) != nullptr);
    return r;
}

Json set_fflags(const Json &changes) {
    std::map<std::string, Json> vals;
    for (auto &[n, v] : changes.fields()) {
        if (v.is_null()) continue;
        if (!flag_name_ok(n)) return Json::obj({{"ok", false}, {"error", tr("이름이 올바르지 않습니다")}});
        if (!allowed(n)) return Json::obj({{"ok", false}, {"error", tr("Roblox 허용 목록에 없는 플래그입니다")}});
        Json c;
        if (!coerce_flag(n, v, c)) return Json::obj({{"ok", false}, {"error", n}});
        vals[n] = c;
    }
    std::vector<std::string> kept;
    Json r = modify_flags([&](Json &ff, std::set<std::string> &man, Json &) {
        for (auto &[n, v] : changes.fields()) {
            if (v.is_null()) {
                if (ff.has(n) && !man.count(n)) kept.push_back(n);
                else ff.erase(n);
            } else {
                ff.set(n, vals[n]);
                man.insert(n);
            }
        }
    });
    r.set("kept", r["ok"].b() ? Json::strs(kept) : Json::arr());
    return r;
}

Json del_fflag(const std::string &name, bool force) {
    if (!force) {
        std::string err;
        Json cfg = read_cfg(err);
        const Json &ff = cfg["fflags"];
        if (err.empty() && ff.is_obj() && ff.has(name) && !manifest(ff).count(name))
            return Json::obj({{"ok", false}, {"manual", true}, {"error", tr("config.json에 직접 넣은 플래그입니다")}});
    }
    return modify_flags([&](Json &ff, std::set<std::string> &, Json &) { ff.erase(name); });
}

Json export_fflags(const std::string &path) {
    std::string err;
    Json cfg = read_cfg(err);
    if (!err.empty()) return Json::obj({{"ok", false}, {"error", err}});
    Json ff = Json::obj();
    if (cfg["fflags"].is_obj())
        for (auto &[k, v] : cfg["fflags"].fields()) if (allowed(k)) ff.set(k, v);
    int e = 0;
    if (!write_plain(path, pyjson(ff, 4, true) + "\n", false, &e)) return Json::obj({{"ok", false}, {"error", oserr(e, path)}});
    return Json::obj({{"ok", true}, {"count", (int)ff.size()}});
}

Json import_fflags(const std::string &path) {
    struct stat st;
    if (stat(path.c_str(), &st) != 0)
        return Json::obj({{"ok", false}, {"error", pct(tr("FastFlag JSON 파일을 읽을 수 없습니다(%s)"), "FileNotFoundError")}});
    if (st.st_size > (1 << 20)) return Json::obj({{"ok", false}, {"error", tr("파일이 너무 큽니다")}});
    bool ok = false;
    Json doc = load_json(path, &ok);
    if (!ok) return Json::obj({{"ok", false}, {"error", pct(tr("FastFlag JSON 파일을 읽을 수 없습니다(%s)"), "JSONDecodeError")}});
    if (doc.is_obj() && doc["fflags"].is_obj()) { Json t = doc["fflags"]; doc = t; }
    if (!doc.is_obj()) return Json::obj({{"ok", false}, {"error", tr("FastFlag JSON 파일이 아닙니다")}});
    Json vals = Json::obj();
    int skipped = 0, ignored = 0;
    for (auto &[n0, v] : doc.fields()) {
        if (vals.size() >= 500) { skipped++; continue; }
        std::string n = sk::strip(n0);
        if (!allowed(n)) { ignored++; continue; }
        bool good = flag_name_ok(n) && (v.type() == Json::Bool || v.is_num() || v.is_str()) && !(v.is_str() && v.s().size() > 200);
        Json c;
        if (good && !coerce_flag(n, v, c)) good = false;
        if (good) vals.set(n, c);
        else skipped++;
    }
    if (vals.size() == 0) return Json::obj({{"ok", false}, {"error", tr("가져올 수 있는 플래그가 없습니다")}, {"ignored", ignored}});
    Json r = modify_flags([&](Json &ff, std::set<std::string> &man, Json &) {
        for (auto &[k, v] : vals.fields()) { ff.set(k, v); man.insert(k); }
    });
    if (r["ok"].b()) { r.set("count", (int)vals.size()); r.set("skipped", skipped); r.set("ignored", ignored); }
    return r;
}

Json apply_preset(const std::string &name, bool only_unset) {
    auto it = PRESETS().find(name);
    if (it == PRESETS().end()) return Json::obj({{"ok", false}, {"error", "unknown preset"}});
    const Preset &p = it->second;
    Json r = modify_flags([&](Json &ff, std::set<std::string> &man, Json &cfg) {
        for (auto &[k, v] : p.sober) {
            const Json *def = default_of(k);
            if (!only_unset || !cfg.has(k) || cfg[k] == *def) cfg.set(k, v);
        }
        auto hw = hwenv();
        if (hw["VULKAN"] == "0" || hw["RENDER"] == "software") {
            const Json &g = cfg["use_opengl"];
            if (!only_unset || !cfg.has("use_opengl") || (g.type() == Json::Bool && !g.b())) cfg.set("use_opengl", true);
        }
        for (auto &[k, v] : p.fflags) {
            if (only_unset && ff.has(k)) continue;
            if (v.is_null()) { if (man.count(k)) ff.erase(k); }
            else { ff.set(k, v); man.insert(k); }
        }
        if (!only_unset) {
            for (auto &[k, v] : PRESETS().at("potato").fflags) {
                bool inp = false;
                for (auto &kv : p.fflags) if (!strcmp(kv.first, k)) inp = true;
                if (!inp && man.count(k)) ff.erase(k);
            }
        }
    });
    if (r["ok"].b()) {
        std::lock_guard<std::mutex> g(OLOCK);
        auto o = opts_map();
        bool had = sk::exists(OPTS());
        for (auto &[k, v] : p.opts) if (!only_unset || !had) o[k] = v.s();
        if (name == "potato" && o["mem"].empty()) o["mem"] = potato_mem();
        else if (name != "potato" && !only_unset && o["preset"] == "potato" && o["mem"] == potato_mem()) o["mem"] = "";
        o["preset"] = name;
        write_opts(o);
    }
    return r;
}

Json first_run() {
    if (sk::exists(STAMP())) return Json::obj({{"ok", true}, {"skipped", true}});
    if (!sk::exists(CFG())) return Json::obj({{"ok", true}, {"later", true}});
    std::string err;
    read_cfg(err);
    if (!sk::exists(MANIFEST())) save_manifest({});
    std::string t = tier();
    Json r = !err.empty() ? Json::obj({{"ok", false}, {"error", err}}) : apply_preset(t == "low" || t == "potato" ? "potato" : "latency", true);
    makedirs(CONF());
    write_plain(STAMP(), std::to_string((long long)time(nullptr)) + (r["ok"].b() ? " ok\n" : " skipped\n"));
    return r;
}

Json reset_config() {
    int e = 0;
    if (sk::exists(CFG())) {
        if (!copy2(CFG(), CFG() + ".delayos-bak", &e)) return Json::obj({{"ok", false}, {"error", oserr(e)}});
        if (!sk::exists(CFG() + ".delayos-orig") && !copy2(CFG(), CFG() + ".delayos-orig", &e))
            return Json::obj({{"ok", false}, {"error", oserr(e)}});
        if (unlink(CFG().c_str()) != 0) return Json::obj({{"ok", false}, {"error", oserr(errno, CFG())}});
    }
    save_manifest({});
    return sk::ok();
}

Json restore_backup() {
    std::string b = CFG() + ".delayos-bak";
    if (!sk::exists(b)) return Json::obj({{"ok", false}, {"error", tr("백업이 없습니다")}});
    std::string text;
    if (!sk::read_file(b, text)) return Json::obj({{"ok", false}, {"error", oserr(errno, b)}});
    Json old;
    if (!parse_cfg(text, old)) return Json::obj({{"ok", false}, {"error", "Expecting value"}});
    int e = 0;
    std::string tmp = CFG() + ".delayos-tmp";
    if (!copy2(b, tmp, &e)) return Json::obj({{"ok", false}, {"error", oserr(e)}});
    if (rename(tmp.c_str(), CFG().c_str()) != 0) return Json::obj({{"ok", false}, {"error", oserr(errno)}});
    if (old.is_obj() && old["fflags"].is_obj()) {
        std::set<std::string> s;
        for (auto &kv : old["fflags"].fields()) s.insert(kv.first);
        save_manifest(s);
    }
    return sk::ok();
}

Json read_opts() { return opts_obj(opts_map()); }

Json set_opt(const std::string &key, const std::string &value) {
    if (!opt_known(key) || !opt_ok(key, value)) return sk::ok(false);
    std::lock_guard<std::mutex> g(OLOCK);
    auto o = opts_map();
    o[key] = value;
    return write_opts(o);
}

Json ui_get() {
    Json u = Json::obj();
    for (auto &[k, v] : UI_DEFAULTS()) u.set(k, v);
    bool ok = false;
    Json d = load_json(UI(), &ok);
    if (ok && d.is_obj()) {
        for (auto &[k, def] : UI_DEFAULTS()) {
            if (!d.has(k)) continue;
            auto t = d[k].type();
            if (t == def.type() || t == Json::Int || t == Json::Num) u.set(k, d[k]);
        }
    }
    return u;
}

Json ui_set(const std::string &key, const Json &value) {
    if (!ui_known(key)) return sk::ok(false);
    std::lock_guard<std::mutex> g(OLOCK);
    return ui_set_locked(key, value);
}

Json shortcuts() {
    std::string dd = desktop_dir();
    Json res = Json::obj({{"desktopDir", dd}});
    for (auto &s : SHORTCUTS) {
        std::map<std::string, std::string> e;
        bool have = read_entry(dd + "/delaystrap-" + s.id + ".desktop", e);
        res.set(s.id, Json::obj({{"desktop", have},
                                 {"name", have && e.count("Name") ? e["Name"] : tr(s.name)},
                                 {"icon", have && e.count("Icon") ? e["Icon"] : std::string(s.icon)}}));
    }
    std::map<std::string, std::string> loc;
    bool have = read_entry(APPS_DIR() + "/org.delayos.delaystrap.desktop", loc);
    // the package (Store) ships the Start entry: run without it there is no entry to show or hide
    bool pkg = sk::exists(SYS_DESKTOP);
    res.set("installed", pkg);
    res.set("startMenu", pkg && !(have && sk::lower(loc["NoDisplay"]) == "true"));
    return res;
}

Json set_desktop(const std::string &sid, bool on, const std::string &name, const std::string &icon) {
    const Sc *sc = sc_of(sid);
    if (!sc) return sk::ok(false);
    std::string dd = desktop_dir(), p = dd + "/delaystrap-" + sid + ".desktop";
    if (!on) {
        if (sk::exists(p) && unlink(p.c_str()) != 0) return Json::obj({{"ok", false}, {"error", oserr(errno, p)}});
        return sk::ok();
    }
    int e = 0;
    if (!makedirs(dd, &e)) return Json::obj({{"ok", false}, {"error", oserr(e, dd)}});
    std::string n = sk::strip(name).empty() ? tr(sc->name) : sk::strip(name);
    std::string ic = sk::strip(icon).empty() ? sc->icon : sk::strip(icon);
    std::string txt = "[Desktop Entry]\nType=Application\nName=" + repl_nl(n) + "\nIcon=" + drop_nl(ic) + "\nExec=" + sc->exec +
                      "\nCategories=Game;\nX-DelayOS-Roblox=" + sid + "\n";
    if (!write_plain(p, txt, false, &e)) return Json::obj({{"ok", false}, {"error", oserr(e, p)}});
    chmod(p.c_str(), 0755);
    return sk::ok();
}

Json set_start_menu(bool on) {
    std::string p = APPS_DIR() + "/org.delayos.delaystrap.desktop";
    if (on) {
        if (sk::exists(p) && unlink(p.c_str()) != 0) return Json::obj({{"ok", false}, {"error", oserr(errno, p)}});
        return sk::ok();
    }
    std::string txt;
    if (!sk::read_file(SYS_DESKTOP, txt)) return Json::obj({{"ok", false}, {"error", oserr(ENOENT, SYS_DESKTOP)}});
    int e = 0;
    if (!makedirs(APPS_DIR(), &e)) return Json::obj({{"ok", false}, {"error", oserr(e)}});
    auto i = txt.find("[Desktop Entry]\n");
    if (i != std::string::npos) txt.insert(i + 16, "NoDisplay=true\n");
    if (!write_plain(p, txt, false, &e)) return Json::obj({{"ok", false}, {"error", oserr(e, p)}});
    return sk::ok();
}

Json mods_cleanup() {
    double st_time;
    if (!mtime_of(MODS_STATE(), st_time)) return Json::obj({{"ok", true}, {"removed", 0}});
    std::string t;
    if (!sk::read_file(MODS_STATE(), t)) return Json::obj({{"ok", true}, {"removed", 0}});
    bool ok = false;
    Json st = Json::parse(t, &ok);
    if (!ok || !st.is_obj()) st = Json::obj();
    std::vector<std::string> ours;
    const Json &cur = st["cursor"];
    if (!(cur.is_null() || (cur.is_str() && (cur.s().empty() || cur.s() == "default"))))
        ours.insert(ours.end(), {"content/textures/Cursors/KeyboardMouse/ArrowCursor.png", "content/textures/Cursors/KeyboardMouse/ArrowFarCursor.png"});
    if (st["death"].truthy()) ours.push_back("content/sounds/ouch.ogg");
    int removed = 0;
    std::string ov = OVERLAY();
    for (auto &rel : ours) {
        std::string p = ov + "/" + rel;
        struct stat ls;
        double mt;
        if (lstat(p.c_str(), &ls) != 0 || !S_ISREG(ls.st_mode) || !mtime_of(p, mt) || mt > st_time + 2) continue;
        if (unlink(p.c_str()) != 0) continue;
        removed++;
        std::string d = sk::dirname(p);
        while (sk::starts(d, ov + "/")) {
            if (rmdir(d.c_str()) != 0) break;
            d = sk::dirname(d);
        }
    }
    unlink(MODS_STATE().c_str());
    return Json::obj({{"ok", true}, {"removed", removed}});
}

std::string game_uri(const std::string &place0, const std::string &kind, const std::string &code, const std::string &instance) {
    std::string place = digits(place0);
    if (kind == "private") {
        std::string c = sk::strip(code);
        auto i = c.find("code=");
        if (i != std::string::npos) { c = c.substr(i + 5); c = c.substr(0, c.find('&')); }
        std::string k;
        for (char ch : c) if ((unsigned char)ch < 0x80 && isalnum((unsigned char)ch)) k += ch;
        return k.empty() ? "" : "roblox://navigation/share_links?code=" + k + "&type=Server";
    }
    if (place.empty()) return "";
    std::string inst;
    for (char ch : instance) if ((unsigned char)ch < 0x80 && (isalnum((unsigned char)ch) || ch == '-')) inst += ch;
    if (kind == "instance" && !inst.empty()) return "roblox://experiences/start?placeId=" + place + "&gameInstanceId=" + inst;
    return "roblox://experiences/start?placeId=" + place;
}

Json games() {
    bool ok = false;
    Json d = load_json(GAMES(), &ok);
    return ok && d.is_arr() ? d : Json::arr();
}

Json add_game(const std::string &name, const std::string &place, const std::string &kind, const std::string &code,
              const std::string &instance) {
    std::string uri = game_uri(place, kind, code, instance);
    if (uri.empty()) return Json::obj({{"ok", false}, {"error", tr("Place ID 또는 비공개 서버 코드를 확인하세요")}});
    Json lst = Json::arr();
    Json cur = games();
    for (auto &g : cur.items()) if (!(g.is_obj() && g["uri"].is_str() && g["uri"].s() == uri)) lst.push(g);
    std::string n = sk::strip(name);
    n = u8prefix(n.empty() ? default_name(place, uri) : n, 80);
    Json all = Json::arr();
    all.push(Json::obj({{"name", n}, {"place", digits(place)}, {"kind", kind}, {"uri", uri}, {"added", (long long)time(nullptr)}}));
    for (auto &g : lst.items()) all.push(g);
    save_games(all);
    return Json::obj({{"ok", true}, {"uri", uri}, {"name", n}});
}

Json del_game(const std::string &uri) {
    Json lst = Json::arr();
    Json cur = games();
    for (auto &g : cur.items()) if (!(g.is_obj() && g["uri"].is_str() && g["uri"].s() == uri)) lst.push(g);
    save_games(lst);
    return sk::ok();
}

Json game_desktop(const std::string &uri, const std::string &name) {
    if (!sk::starts(uri, "roblox://")) return sk::ok(false);
    std::string dd = desktop_dir(), safe, clean;
    for (char c : uri) if ((unsigned char)c < 0x80 && isalnum((unsigned char)c)) safe += c;
    if (safe.size() > 24) safe = safe.substr(safe.size() - 24);
    for (char c : uri) if ((unsigned char)c < 0x80 && (isalnum((unsigned char)c) || strchr(":/?&=._-", c))) clean += c;
    std::string p = dd + "/delaystrap-game-" + safe + ".desktop";
    int e = 0;
    if (!makedirs(dd, &e)) return Json::obj({{"ok", false}, {"error", oserr(e, dd)}});
    std::string txt = "[Desktop Entry]\nType=Application\nName=" + u8prefix(repl_nl(name), 80) +
                      "\nIcon=delayos-delaystrap\nExec=/usr/share/delayos/apps/delaystrap/launch --play \"" + clean +
                      "\"\nCategories=Game;\n";
    if (!write_plain(p, txt, false, &e)) return Json::obj({{"ok", false}, {"error", oserr(e, p)}});
    chmod(p.c_str(), 0755);
    return sk::ok();
}

std::vector<std::string> integrations() {
    std::vector<std::string> out;
    std::string t;
    if (!sk::read_file(WITH(), t)) return out;
    for (auto &l : sk::split(t, '\n')) if (!sk::strip(l).empty() && !sk::starts(l, "#")) out.push_back(l);
    return out;
}

Json set_integrations(const std::vector<std::string> &lines) {
    std::vector<std::string> ls;
    for (auto &l : lines) { std::string s = sk::strip(repl_nl(l)); if (!s.empty()) ls.push_back(s); }
    if (ls.empty()) {
        if (sk::exists(WITH()) && unlink(WITH().c_str()) != 0) return Json::obj({{"ok", false}, {"error", oserr(errno, WITH())}});
        return sk::ok();
    }
    int e = 0;
    if (!makedirs(CONF(), &e)) return Json::obj({{"ok", false}, {"error", oserr(e)}});
    if (ls.size() > 20) ls.resize(20);
    if (!write_plain(WITH(), sk::join(ls, "\n") + "\n", false, &e)) return Json::obj({{"ok", false}, {"error", oserr(e, WITH())}});
    return sk::ok();
}

Json storage() {
    return Json::obj({{"cache", du(VAR() + "/cache")}, {"logs", du(LOGS())}, {"data", du(VAR() + "/data")},
                      {"config", du(VAR() + "/config")}, {"var", VAR()}, {"overlay", du(OVERLAY())}});
}

Json cleanup(const std::string &what, int days) {
    std::string root = what == "cache" ? VAR() + "/cache" : what == "logs" ? LOGS() : "";
    if (root.empty() || !sk::is_dir(root)) return Json::obj({{"ok", true}, {"removed", 0}});
    long long removed = 0;
    time_t now = time(nullptr);
    for (auto &[p, st] : files_under(root)) {
        if (what == "logs" && now - st.st_mtime < (long long)std::max(0, days) * 86400) continue;
        if (unlink(p.c_str()) == 0) removed += st.st_size;
    }
    return Json::obj({{"ok", true}, {"removed", removed}});
}

Json export_profile(const std::string &path) {
    std::string err;
    Json cfg = read_cfg(err);
    Json doc = Json::obj({{"delaystrap-profile", 1}, {"opts", read_opts()}, {"ui", ui_get()}, {"games", games()},
                          {"integrations", Json::strs(integrations())}, {"sober", err.empty() ? cfg : Json()}});
    int e = 0;
    if (!write_plain(path, pyjson(doc, 1, false), false, &e)) return Json::obj({{"ok", false}, {"error", oserr(e, path)}});
    return sk::ok();
}

Json import_profile(const std::string &path) {
    bool ok = false;
    std::string t;
    if (!sk::read_file(path, t)) return Json::obj({{"ok", false}, {"error", oserr(errno ? errno : ENOENT, path)}});
    Json doc = Json::parse(t, &ok);
    if (!ok) return Json::obj({{"ok", false}, {"error", "Expecting value"}});
    if (!doc.is_obj() || !(doc["delaystrap-profile"].type() == Json::Int && doc["delaystrap-profile"].i() == 1))
        return Json::obj({{"ok", false}, {"error", tr("DelayOS 로블록스 설정 파일이 아닙니다")}});
    if (doc["sober"].is_obj()) {
        Json sober = doc["sober"];
        Json r = modify([&](Json &cfg) { cfg = sober; });
        if (!r["ok"].b()) return r;
        std::set<std::string> s;
        if (sober["fflags"].is_obj())
            for (auto &kv : sober["fflags"].fields()) if (allowed(kv.first)) s.insert(kv.first);
        save_manifest(s);
    }
    if (doc["opts"].is_obj()) {
        std::lock_guard<std::mutex> g(OLOCK);
        auto o = opts_map();
        for (auto &[k, v] : doc["opts"].fields()) {
            std::string sv = py_str(v);
            if (opt_known(k) && opt_ok(k, sv)) o[k] = sv;
        }
        write_opts(o);
    }
    if (doc["ui"].is_obj())
        for (auto &[k, v] : doc["ui"].fields()) if (ui_known(k) && k != "setupDone") ui_set(k, v);
    if (doc["games"].is_arr()) {
        Json lst = Json::arr();
        for (auto &g : doc["games"].items())
            if (g.is_obj() && sk::starts(py_str(g["uri"].is_null() ? Json("") : g["uri"]), "roblox://")) lst.push(g);
        save_games(lst);
    }
    int skipped = 0;
    if (doc["integrations"].is_arr())
        for (auto &l : doc["integrations"].items()) if (!sk::strip(py_str(l)).empty()) skipped++;
    return Json::obj({{"ok", true}, {"skippedCommands", skipped}});
}

Json news() {
    bool ok = false;
    Json notes = load_json(std::string(HERE) + "/news.json", &ok);
    if (!ok) return Json::arr();
    if (!notes.is_arr()) return notes;
    for (auto &n : notes.items()) {
        if (!n.is_obj()) continue;
        if (n["title"].is_str()) n.set("title", tr(n["title"].s()));
        if (Json *it = n.find("items"); it && it->is_arr())
            for (auto &x : it->items()) if (x.is_str()) x = Json(tr(x.s()));
    }
    return notes;
}

Json gpu() {
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    double gb = (double)sysconf(_SC_PAGESIZE) * sysconf(_SC_PHYS_PAGES) / (1024.0 * 1024 * 1024);
    return Json::obj({{"nvidia", sk::exists("/proc/driver/nvidia/version")}, {"cpus", n > 0 ? n : 1}, {"memGB", (long long)std::nearbyint(gb)}});
}

Json handler_status() {
    static const char *S[] = {"x-scheme-handler/roblox", "x-scheme-handler/roblox-player"};
    std::string res[2];
    sk::parallel({[&] { res[0] = sk::pyout({"xdg-mime", "query", "default", S[0]}, 10); },
                  [&] { res[1] = sk::pyout({"xdg-mime", "query", "default", S[1]}, 10); }});
    bool ours = res[0] == "org.delayos.delaystrap.desktop" && res[1] == "org.delayos.delaystrap.desktop";
    return Json::obj({{"ours", ours}, {"handlers", Json::obj({{S[0], res[0]}, {S[1], res[1]}})}});
}

Json set_handler() {
    for (auto *s : {"x-scheme-handler/roblox", "x-scheme-handler/roblox-player"}) {
        int rc = sk::run({"xdg-mime", "default", "org.delayos.delaystrap.desktop", s}, 10);
        if (rc != 0)
            return Json::obj({{"ok", false}, {"error", "Command '['xdg-mime', 'default', 'org.delayos.delaystrap.desktop', '" + std::string(s) +
                                                       "']' returned non-zero exit status " + std::to_string(rc) + "."}});
    }
    return sk::ok();
}

std::string logs_dir() { return sk::is_dir(LOGS()) ? LOGS() : sk::is_dir(VAR()) ? VAR() : HOME(); }

Json gbs_status() {
    Json res = Json::obj({{"path", GBS()}, {"exists", sk::exists(GBS())}, {"running", sober_running()}, {"items", Json::arr()}});
    if (!res["exists"].b()) return res;
    std::string text;
    if (!sk::read_file(GBS(), text)) { res.set("error", oserr(errno, GBS())); return res; }
    Json items = Json::arr();
    for (auto &p : gbs_props(text)) {
        const Known *k = gbs_known(p.name);
        items.push(Json::obj({{"name", p.name}, {"type", p.type}, {"value", html_unescape(p.raw)}, {"known", k != nullptr},
                              {"hint", k ? tr(k->hint) : ""}}));
    }
    res.set("items", items);
    return res;
}

bool sober_running() { return sk::run({"pgrep", "-x", "sober"}, 5) == 0; }

Json gbs_set(const std::string &name, const std::string &value) {
    if (name.empty() || !std::all_of(name.begin(), name.end(), [](char c) { return (unsigned char)c < 0x80 && (isalnum((unsigned char)c) || c == '_'); }))
        return Json::obj({{"ok", false}, {"error", tr("이름이 올바르지 않습니다")}});
    std::lock_guard<std::mutex> g(GLOCK);
    if (!sk::exists(GBS())) return Json::obj({{"ok", false}, {"error", tr("Roblox 설정 파일이 아직 없습니다. 게임을 한 번 실행한 뒤 닫고 다시 여세요.")}});
    if (sober_running()) return Json::obj({{"ok", false}, {"error", tr("Roblox가 실행 중입니다. 게임을 끝낸 뒤 바꾸세요(실행 중에 바꾸면 Roblox가 종료할 때 덮어씁니다).")}});
    std::string text;
    if (!sk::read_file(GBS(), text)) return Json::obj({{"ok", false}, {"error", oserr(errno, GBS())}});
    const Prop *hit = nullptr;
    auto props = gbs_props(text);
    for (auto &p : props) if (p.name == name) { hit = &p; break; }
    if (!hit) return Json::obj({{"ok", false}, {"error", tr("이 설정은 파일에 없습니다")}});
    std::string nv;
    if (!gbs_fmt(hit->type, value, nv)) return Json::obj({{"ok", false}, {"error", tr("값이 올바르지 않습니다")}});
    if (const Known *k = gbs_known(name); k && (hit->type == "int" || hit->type == "float")) {
        double x = strtod(nv.c_str(), nullptr);
        if (!(k->min <= x && x <= k->max)) return Json::obj({{"ok", false}, {"error", pct2(tr("%s ~ %s 사이여야 합니다"), k->min_s, k->max_s)}});
    }
    std::string out = text.substr(0, hit->vstart) + nv + text.substr(hit->vend);
    int e = 0;
    std::string orig = GBS() + ".delayos-orig";
    bool w = (sk::exists(orig) || copy2(GBS(), orig, &e)) && copy2(GBS(), GBS() + ".delayos-bak", &e) &&
             write_replace(GBS(), GBS() + ".delayos-tmp", out, true, &e);
    if (!w) return Json::obj({{"ok", false}, {"error", pct(tr("저장하지 못했습니다: %s"), oserr(e))}});
    return sk::ok();
}

Json gbs_restore() {
    std::string bak = GBS() + ".delayos-bak";
    std::lock_guard<std::mutex> g(GLOCK);
    if (!sk::exists(bak)) return Json::obj({{"ok", false}, {"error", tr("백업이 없습니다")}});
    if (sober_running()) return Json::obj({{"ok", false}, {"error", tr("Roblox가 실행 중입니다")}});
    int e = 0;
    if (!copy2(bak, GBS(), &e)) return Json::obj({{"ok", false}, {"error", oserr(e)}});
    return sk::ok();
}

Json mangohud_info(const std::string *deploy) {
    std::string d = deploy ? *deploy : deploy_dir();
    const char *EXT = "org.freedesktop.Platform.VulkanLayer.MangoHud";
    if (d.empty()) return Json::obj({{"available", false}, {"branch", ""}, {"ext", ""}, {"reason", tr("Sober가 설치되어 있지 않습니다")}});
    std::string br = sober_runtime(d);
    if (br.empty())
        return Json::obj({{"available", false}, {"branch", ""}, {"ext", ""}, {"reason", tr("Sober가 쓰는 런타임 버전을 알 수 없습니다")}});
    std::string ext = std::string(EXT) + "//" + br;
    struct utsname u;
    uname(&u);
    for (auto &base : {std::string("/var/lib/flatpak"), DATA() + "/flatpak"})
        if (sk::exists(base + "/runtime/" + EXT + "/" + u.machine + "/" + br + "/active"))
            return Json::obj({{"available", true}, {"branch", br}, {"ext", ext}, {"reason", ""}});
    return Json::obj({{"available", false}, {"branch", br}, {"ext", ext},
                      {"reason", pct(tr("Flatpak용 MangoHud 확장(%s)이 없습니다. DelayOS에 깔린 MangoHud는 Sober 안에서 보이지 않습니다."), ext)}});
}

Json mangohud_install() {
    std::string d = deploy_dir();
    Json info = mangohud_info(&d);
    if (info["available"].b()) return Json::obj({{"ok", true}, {"text", tr("이미 설치되어 있습니다")}});
    if (info["ext"].s().empty()) return Json::obj({{"ok", false}, {"error", info["reason"]}});
    std::string scope = sk::starts(d, "/var/") ? "--system" : "--user";
    auto r = sk::sh({"flatpak", "install", "-y", "--noninteractive", scope, "flathub", info["ext"].s()}, 1800, {}, nullptr, true);
    if (r.rc == 127 && r.out.empty()) return Json::obj({{"ok", false}, {"error", "flatpak"}});
    if (r.rc != 0) return Json::obj({{"ok", false}, {"error", u8tail(r.out, 300)}});
    return Json::obj({{"ok", true}, {"text", tr("MangoHud 확장을 설치했습니다")}});
}

Json health() {
    Json res = Json::arr();
    std::pair<int, std::string> web[2];
    std::string virt;
    Nv nv;
    bool have_nv = false;
    sk::parallel({[&] { web[0] = http("https://sober.vinegarhq.org/"); },
                  [&] { web[1] = http("https://www.roblox.com/"); },
                  [&] {
                      auto r = sk::sh({"systemd-detect-virt"}, 5);
                      virt = r.rc == 127 ? "none" : sk::strip(r.out);
                      have_nv = nv_ext(nv);
                  }});
    if (virt != "none" && !virt.empty())
        res.push(Json::obj({{"level", "bad"}, {"text", pct(tr("가상 머신(%s) 안에서는 Sober가 그래픽 오류로 켜지지 않습니다. VMware/VirtualBox는 Roblox가 필요한 GPU(Vulkan/GLES)를 주지 않습니다. 실제 PC에 설치해서 쓰세요."), virt)}}));
    if (have_nv) {
        if (nv.have) res.push(Json::obj({{"level", "ok"}, {"text", pct(tr("NVIDIA 드라이버 %s 와 Flatpak 그래픽 확장이 일치합니다."), nv.ver)}}));
        else res.push(Json::obj({{"level", "bad"}, {"fix", "nvidia"},
                                 {"text", pct2(tr("NVIDIA 드라이버 %s 용 Flatpak 그래픽 확장(%s)이 없습니다. 이것이 'You might have to run flatpak update'/그래픽 오류의 가장 흔한 원인입니다."), nv.ver, nv.ext)}}));
    } else if (virt == "none" || virt.empty()) {
        if (!sk::exists("/dev/dri/renderD128"))
            res.push(Json::obj({{"level", "bad"}, {"text", tr("그래픽 장치(/dev/dri/renderD128)가 없습니다. GPU 드라이버가 불러와지지 않았습니다.")}}));
    }
    auto [code, srv] = web[0];
    if (code == 0)
        res.push(Json::obj({{"level", "bad"}, {"text", pct(tr("sober.vinegarhq.org에 연결할 수 없습니다(%s). 인터넷/DNS를 확인하세요."), srv)}, {"fix", "dns"}}));
    else if (code == 403 || code == 429 || code == 503 || sk::contains(srv, "cloudflare"))
        res.push(Json::obj({{"level", "bad"}, {"fix", "dns"},
                            {"text", pct(tr("Cloudflare가 이 연결을 막고 있습니다(HTTP %d). 통신사/공유기 DNS·IP 평판 때문에 생기며 DelayStrap이 우회할 수는 없습니다. DNS를 1.1.1.1로 바꾸거나 다른 네트워크(휴대폰 핫스팟)로 시도하세요."), std::to_string(code))}}));
    else
        res.push(Json::obj({{"level", "ok"}, {"text", pct(tr("sober.vinegarhq.org 연결 정상(HTTP %d)."), std::to_string(code))}}));
    auto [c2, s2] = web[1];
    bool good = c2 > 0 && c2 < 400;
    res.push(Json::obj({{"level", good ? "ok" : "warn"}, {"text", "roblox.com: HTTP " + std::to_string(c2) + " " + (good ? "" : s2)}}));
    return res;
}

Json fix_nvidia() {
    Nv nv;
    if (!nv_ext(nv)) return Json::obj({{"ok", false}, {"error", tr("NVIDIA 드라이버가 없습니다")}});
    if (nv.have) return Json::obj({{"ok", true}, {"text", tr("이미 설치되어 있습니다")}});
    auto r = sk::sh({"flatpak", "install", "-y", "--noninteractive", "flathub", nv.ext}, 1800, {}, nullptr, true);
    if (r.rc == 127 && r.out.empty()) return Json::obj({{"ok", false}, {"error", "flatpak"}});
    if (r.rc != 0) return Json::obj({{"ok", false}, {"error", u8tail(r.out, 300)}});
    return Json::obj({{"ok", true}, {"text", nv.ext + tr(" 설치 완료")}});
}

Json history() {
    Json out = Json::arr();
    Json hl = hist_load();
    for (auto &e : hl.items())
        out.push(Json::obj({{"place", e["place"]}, {"name", e["name"]}, {"last", e["last"]}, {"secs", e["secs"]}, {"count", e["count"]}}));
    return out;
}
Json history_clear() { return sk::ok(hist_change([](Json &l) { l = Json::arr(); return true; })); }
Json history_remove(const std::string &place) {
    std::string p = hist_digits(Json(place));
    if (p.empty()) return sk::ok(false);
    return sk::ok(hist_change([&](Json &l) {
        Json n = Json::arr();
        for (auto &e : l.items()) if (e["place"].s() != p) n.push(e);
        l = n;
        return true;
    }));
}

bool onboard_need() {
    glob_t g{};
    bool base = false, all = true;
    std::string pat = VAR() + "/data/sober/packages/*/com.roblox.client/*.apk";
    if (glob(pat.c_str(), 0, nullptr, &g) == 0) {
        for (size_t i = 0; i < g.gl_pathc; i++) {
            std::string p = g.gl_pathv[i];
            if (sk::basename(p) == "base.apk") base = true;
            // a finished APK (ZIP) has the end-of-central-directory record in its last 64 KiB
            bool done = false;
            int fd = open(p.c_str(), O_RDONLY | O_CLOEXEC);
            if (fd >= 0) {
                off_t n = lseek(fd, 0, SEEK_END);
                if (n >= 22) {
                    off_t from = std::max<off_t>(0, n - 65557);
                    std::string buf((size_t)(n - from), '\0');
                    if (pread(fd, buf.data(), buf.size(), from) == (ssize_t)buf.size())
                        done = buf.find(std::string("PK\x05\x06", 4)) != std::string::npos;
                }
                close(fd);
            }
            if (!done) all = false;
        }
    }
    globfree(&g);
    return !(base && all);
}

bool onboard_cancel() {
    std::string run = sk::env("XDG_RUNTIME_DIR");
    std::string pf = (run.empty() ? "/tmp" : run) + "/delaystrap-setup.pid";
    long long pid;
    if (!py_int_of(sk::read_file(pf), pid) || pid <= 0) return false;
    std::string cmd;
    if (!sk::read_file("/proc/" + std::to_string(pid) + "/cmdline", cmd) || !sk::contains(cmd, "onboard.py")) return false;
    return kill((pid_t)pid, SIGTERM) == 0;
}
} // namespace dsb
