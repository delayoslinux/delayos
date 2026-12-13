// Display colour profiles through kscreen-doctor (Plasma 6). Port of apps/settings/sb/iccprof.py.
//     output.<name>.iccprofile.<path>                 the ICC file (the rest of the argument is the path, dots and all)
//     output.<name>.colorProfileSource.sRGB|ICC|EDID  which profile KWin uses (Plasma 6.2+; sRGB = none)
// kscreen-doctor -j lists "iccProfilePath" only for an output that can take a profile (Capability::IccProfile);
// the source is not in its JSON, so it is read from KWin's own ~/.config/kwinoutputconfig.json.
// A picked file is copied to ~/.local/share/icc/ first (KWin keeps the path; a file in Downloads may go away).
// Difference on purpose: the output name must match ^[A-Za-z0-9._-]+$ completely; Python's "$" also let a
// trailing newline through.
#include "iccprof.h"

#include <algorithm>
#include <cctype>
#include <climits>
#include <cstdlib>
#include <fcntl.h>
#include <locale.h>
#include <map>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
#include <wctype.h>

namespace ds::settings::sb::iccprof {
namespace {

const char *const SOURCES[] = {"sRGB", "ICC", "EDID"};

bool is_source(std::string_view s) {
    for (auto *x : SOURCES)
        if (s == x) return true;
    return false;
}

std::string icc_dir() { return home() + "/.local/share/icc"; }
std::vector<std::string> sys_dirs() {
    return {"/usr/share/color/icc", "/var/lib/colord/icc", home() + "/.local/share/color/icc"};
}

bool valid_name(const std::string &n) {
    if (n.empty()) return false;
    for (char c : n)
        if (!(isalnum((unsigned char)c) && (unsigned char)c < 0x80) && c != '.' && c != '_' && c != '-') return false;
    return true;
}

// os.path.realpath (non-strict): resolve what exists, keep the rest as written
std::string realpath_py(const std::string &p) {
    char buf[PATH_MAX];
    if (::realpath(p.c_str(), buf)) return buf;
    auto i = p.rfind('/');
    if (i == std::string::npos || p == "/") return p;
    std::string dir = i == 0 ? "/" : realpath_py(p.substr(0, i));
    std::string base = p.substr(i + 1);
    if (base.empty() || base == ".") return dir;
    if (base == "..") return dirname(dir);
    return (dir == "/" ? "" : dir) + "/" + base;
}

// os.path.expanduser: "~", "~/x" and "~user/x"
std::string expanduser(const std::string &p) {
    if (p.empty() || p[0] != '~') return p;
    size_t slash = p.find('/');
    std::string user = p.substr(1, slash == std::string::npos ? std::string::npos : slash - 1);
    std::string rest = slash == std::string::npos ? "" : p.substr(slash);
    std::string h;
    if (user.empty()) {
        h = home();
    } else {
        passwd *pw = getpwnam(user.c_str());
        if (!pw || !pw->pw_dir) return p;
        h = pw->pw_dir;
    }
    if (h.size() > 1 && h.back() == '/') h.pop_back();
    return h + rest;
}

Json kscreen() {
    Run r = sh({"kscreen-doctor", "-j"}, 10);
    bool ok = false;
    Json j = Json::parse(r.out, &ok);
    if (!ok || !j.is_obj() || !j["outputs"].is_arr()) return Json::arr();
    return j["outputs"];
}

struct Src { Json src, icc; };

// connector name -> {src: sRGB|ICC|EDID, icc: path} from KWin's output config
std::map<std::string, Src> kwin_sources() {
    std::map<std::string, Src> res;
    std::string text;
    if (!read_file(config_home() + "/kwinoutputconfig.json", text)) return res;
    bool ok = false;
    Json data = Json::parse(text, &ok);
    if (!ok) return res;
    std::vector<Json> blocks;
    if (data.is_arr()) blocks = data.items();
    else blocks.push_back(data);
    for (auto &block : blocks) {
        if (!block.is_obj() || block["name"].s() != "outputs" || !block["name"].is_str()) continue;
        for (auto &o : block["data"].items()) {
            if (!o.is_obj()) continue;
            const Json &n = o["connectorName"];
            if (!n.truthy() || !n.is_str()) continue;
            res[n.s()] = {o.has("colorProfileSource") ? o["colorProfileSource"] : Json(""),
                          o.has("iccProfilePath") ? o["iccProfilePath"] : Json("")};
        }
    }
    return res;
}

off_t file_size(const std::string &p) {
    struct stat st;
    return ::stat(p.c_str(), &st) == 0 ? st.st_size : -1;
}

// an ICC profile has the "acsp" signature at byte 36
bool is_icc(const std::string &path) {
    off_t sz = file_size(path);
    if (sz < 0 || sz > 32 * 1024 * 1024) return false;
    int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    char head[40];
    size_t got = 0;
    while (got < sizeof head) {
        ssize_t n = ::read(fd, head + got, sizeof head - got);
        if (n <= 0) break;
        got += (size_t)n;
    }
    ::close(fd);
    return got == 40 && std::string_view(head + 36, 4) == "acsp";
}

bool same(const std::string &a, const std::string &b) {
    off_t sa = file_size(a), sb_ = file_size(b);
    if (sa < 0 || sb_ < 0 || sa != sb_) return false;
    std::string da, db;
    if (!read_file(a, da) || !read_file(b, db)) return false;
    return da == db;
}

bool icc_ext(const std::string &n) {
    std::string l = lower(n);
    return ends(l, ".icc") || ends(l, ".icm");
}

Json profiles() {
    Json res = Json::arr();
    std::vector<std::string> seen;
    std::vector<std::string> dirs{icc_dir()};
    for (auto &d : sys_dirs()) dirs.push_back(d);
    for (auto &d : dirs) {
        for (auto &n : list_dir(d)) {
            std::string p = d + "/" + n;
            if (!icc_ext(n) || std::find(seen.begin(), seen.end(), p) != seen.end() || !is_file(p)) continue;
            seen.push_back(p);
            auto dot = n.rfind('.');
            res.push(Json::obj({{"path", p}, {"name", n.substr(0, dot)}, {"mine", d == icc_dir()}}));
        }
    }
    return res;
}

// Python \w on text: letters, digits (any script) and "_"; non-ASCII judged by the C.UTF-8 ctype tables
bool word_cp(char32_t c) {
    if (c < 0x80) return isalnum((int)c) || c == '_';
    static locale_t loc = newlocale(LC_CTYPE_MASK, "C.UTF-8", (locale_t)0);
    return loc ? iswalnum_l((wint_t)c, loc) != 0 : true;
}

// re.sub(r"[^\w.+-]", "_", s): one "_" per character
std::string sanitize(const std::string &s) {
    std::string o;
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = (unsigned char)s[i];
        size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
        if (i + len > s.size()) len = 1;
        char32_t cp = len == 1 ? c : (char32_t)(c & (0x7F >> len));
        for (size_t k = 1; k < len; ++k) cp = (cp << 6) | ((unsigned char)s[i + k] & 0x3F);
        if (word_cp(cp) || cp == '.' || cp == '+' || cp == '-') o.append(s, i, len);
        else o += '_';
        i += len;
    }
    return o;
}

// os.path.splitext on a base name: a leading dot does not start an extension
std::pair<std::string, std::string> splitext(const std::string &b) {
    auto dot = b.rfind('.');
    auto first = b.find_first_not_of('.');
    if (dot == std::string::npos || first == std::string::npos || first > dot) return {b, ""};
    return {b.substr(0, dot), b.substr(dot)};
}

bool apply(const std::vector<std::string> &args) {
    std::vector<std::string> cmd{"kscreen-doctor"};
    cmd.insert(cmd.end(), args.begin(), args.end());
    return sh(cmd, 15).rc == 0;
}

} // namespace

// src: "sRGB" (none), "ICC", "EDID"; when this Plasma does not say (older than 6.2) a set file means ICC
Json outputs() {
    auto kw = kwin_sources();
    Json res = Json::arr();
    Json outs = kscreen();
    for (auto &op : outs.items()) {
        if (!op.is_obj()) continue;
        if ((op.has("connected") && !op["connected"].truthy()) || (op.has("enabled") && !op["enabled"].truthy()))
            continue;
        Json n = op.has("name") ? op["name"] : Json("");
        auto it = kw.find(n.s());
        bool known = it != kw.end() && n.is_str();
        Json icc = op.has("iccProfilePath") ? op["iccProfilePath"] : known ? it->second.icc : Json("");
        if (!icc.truthy()) icc = Json("");
        Json src = known && it->second.src.truthy() ? it->second.src : Json(icc.truthy() ? "ICC" : "sRGB");
        res.push(Json::obj({{"name", n}, {"label", n}, {"capable", op.has("iccProfilePath")}, {"icc", icc},
                            {"iccName", basename(icc.s())},
                            {"src", src.is_str() && is_source(src.s()) ? src : Json("sRGB")}}));
    }
    return Json::obj({{"outputs", res}, {"profiles", profiles()}});
}

// sRGB (사용 안 함), EDID (모니터가 알려 주는 색), ICC (the file set before)
Json set_source(const std::string &name, const std::string &src) {
    if (!valid_name(name) || !is_source(src)) return Json::obj({{"ok", false}, {"error", "invalid"}});
    if (apply({"output." + name + ".colorProfileSource." + src})) return Json::obj({{"ok", true}});
    // Plasma before 6.2 has no colorProfileSource: none = an empty profile path; EDID cannot be chosen there
    if (src == "sRGB") return Json::obj({{"ok", apply({"output." + name + ".iccprofile."})}});
    return Json::obj({{"ok", false}, {"error", "unsupported"}});
}

Json set_profile(const std::string &name, const std::string &path_in) {
    std::string path = realpath_py(expanduser(path_in));
    if (!valid_name(name)) return Json::obj({{"ok", false}, {"error", "invalid"}});
    if (!is_file(path) || !is_icc(path)) return Json::obj({{"ok", false}, {"error", "notIcc"}});
    std::string dst = path;
    std::vector<std::string> dirs{icc_dir()};
    for (auto &d : sys_dirs()) dirs.push_back(d);
    bool kept = false;
    for (auto &d : dirs)
        if (starts(path, realpath_py(d) + "/")) kept = true;
    if (!kept) {
        std::string dir = icc_dir();
        std::string base = sanitize(basename(path));
        if (!icc_ext(base)) base += ".icc";
        if (!mkdirs(dir) && !is_dir(dir)) return Json::obj({{"ok", false}, {"error", "copy"}});
        dst = dir + "/" + base;
        if (exists(dst) && !same(path, dst)) {
            auto [stem, ext] = splitext(base);
            int i = 2;
            while (exists(dir + "/" + stem + "-" + std::to_string(i) + ext)) ++i;
            dst = dir + "/" + stem + "-" + std::to_string(i) + ext;
        }
        if (!exists(dst)) {
            std::string data;
            if (!read_file(path, data) || !write_file(dst, data)) return Json::obj({{"ok", false}, {"error", "copy"}});
        }
    }
    // one call, one configuration change; Plasma 6.0 / 6.1 do not know colorProfileSource (a path alone turns it on)
    if (apply({"output." + name + ".iccprofile." + dst, "output." + name + ".colorProfileSource.ICC"}))
        return Json::obj({{"ok", true}, {"path", dst}});
    return Json::obj({{"ok", apply({"output." + name + ".iccprofile." + dst})}, {"path", dst}});
}

SB_FN("iccprof.outputs", [](const Json &) -> Json { return outputs(); });
SB_FN("iccprof.set_source", [](const Json &a) -> Json { return set_source(a[size_t{0}].s(), a[1].s()); });
SB_FN("iccprof.set_profile", [](const Json &a) -> Json { return set_profile(a[size_t{0}].s(), a[1].s()); });

} // namespace ds::settings::sb::iccprof
