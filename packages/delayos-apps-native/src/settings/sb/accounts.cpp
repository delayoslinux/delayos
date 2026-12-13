// 하는 일: 지금 로그인한 사람의 이름, 사진, 관리자 여부를 읽고 이름(AccountsService)과 사진(~/.face.icon)을 바꿔요.
// 부르는 곳: 설정 앱 main.qml(창을 열 때 "sb.accounts.me")과 Accounts.qml ("sb.accounts.<함수>").
#include "accounts.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <grp.h>
#include <mutex>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ds::settings::sb::accounts {

static const int AVATAR_PX = 256;                              // a square PNG of this size is written
static const long long AVATAR_MAX_FILE = 64LL * 1024 * 1024;   // larger files are not read at all
static const long long AVATAR_MAX_PIXELS = 100LL * 1000 * 1000;

// getpwent/getgrent share one enumeration state per process
static std::mutex &ent_lock() { static std::mutex m; return m; }

struct Pw { std::string name, gecos, dir, shell; uid_t uid = 0; };
static bool my_pw(Pw &o) {
    std::vector<char> buf(16384);
    passwd pw, *res = nullptr;
    if (getpwuid_r(getuid(), &pw, buf.data(), buf.size(), &res) != 0 || !res) return false;
    o = {pw.pw_name ? pw.pw_name : "", pw.pw_gecos ? pw.pw_gecos : "", pw.pw_dir ? pw.pw_dir : "", pw.pw_shell ? pw.pw_shell : "",
         pw.pw_uid};
    return true;
}

Json me() {
    Pw u;
    if (!my_pw(u)) return err(fmt("KeyError: 'getpwuid(): uid not found: %u'", (unsigned)getuid()));
    std::string full = split(u.gecos, ',')[0];
    if (full.empty()) full = u.name;
    std::vector<std::string> groups, others;
    {
        std::lock_guard<std::mutex> g(ent_lock());
        setgrent();
        while (group *gr = getgrent()) {
            for (char **m = gr->gr_mem; m && *m; m++)
                if (u.name == *m) { groups.emplace_back(gr->gr_name); break; }
        }
        endgrent();
        setpwent();
        while (passwd *p = getpwent())
            if (p->pw_uid >= 1000 && p->pw_uid < 60000 && u.name != p->pw_name) others.emplace_back(p->pw_name);
        endpwent();
    }
    bool admin = std::find(groups.begin(), groups.end(), "wheel") != groups.end() ||
                 std::find(groups.begin(), groups.end(), "sudo") != groups.end();
    std::string avatar;
    long long rev = 0;
    for (auto &p : {expand_user("~/.face.icon"), expand_user("~/.face"), "/var/lib/AccountsService/icons/" + u.name}) {
        if (!is_file(p)) continue;
        avatar = p;
        // the pages add this to the image URL: the picture keeps its path when it changes
        struct stat st;
        if (stat(p.c_str(), &st) == 0) rev = ((long long)st.st_mtim.tv_sec * 1000000000LL + st.st_mtim.tv_nsec) / 1000000;
        break;
    }
    return Json::obj({
        {"user", u.name}, {"name", full}, {"admin", admin}, {"avatar", avatar}, {"avatarRev", rev},
        {"kind", tr("로컬 계정 · ") + (admin ? tr("관리자") : tr("표준 사용자"))},
        {"others", Json::strs(others)}, {"home", u.dir}, {"shell", basename(u.shell)},
    });
}

// ---- picture: any format the system's ffmpeg reads -> a square PNG of at most AVATAR_PX, centre-cropped

// EXIF orientation of a JPEG (1 when none): ffmpeg does not apply it, Qt's autoTransform did
static int jpeg_orientation(const std::string &path) {
    std::string d;
    if (!read_file(path, d, 256 * 1024) || d.size() < 4 || (unsigned char)d[0] != 0xFF || (unsigned char)d[1] != 0xD8) return 1;
    size_t p = 2;
    auto u16 = [&](size_t at, bool le) -> unsigned {
        return le ? (unsigned char)d[at] | (unsigned char)d[at + 1] << 8 : (unsigned char)d[at] << 8 | (unsigned char)d[at + 1];
    };
    auto u32 = [&](size_t at, bool le) -> uint32_t {
        return le ? (uint32_t)u16(at, true) | (uint32_t)u16(at + 2, true) << 16 : (uint32_t)u16(at, false) << 16 | u16(at + 2, false);
    };
    while (p + 4 <= d.size() && (unsigned char)d[p] == 0xFF) {
        unsigned char mk = d[p + 1];
        if (mk == 0xD8 || (mk >= 0xD0 && mk <= 0xD7) || mk == 0x01) { p += 2; continue; }
        if (mk == 0xDA || mk == 0xD9) break;
        size_t len = u16(p + 2, false);
        if (len < 2 || p + 2 + len > d.size()) break;
        if (mk == 0xE1 && len >= 16 && d.compare(p + 4, 6, std::string("Exif\0\0", 6)) == 0) {
            size_t t = p + 10, end = p + 2 + len;
            bool le = d[t] == 'I';
            if (t + 8 > end || u16(t + 2, le) != 42) return 1;
            size_t ifd = t + u32(t + 4, le);
            if (ifd + 2 > end) return 1;
            unsigned n = u16(ifd, le);
            for (unsigned k = 0; k < n; k++) {
                size_t e = ifd + 2 + 12 * k;
                if (e + 12 > end) break;
                if (u16(e, le) == 0x0112) {
                    unsigned v = u16(e + 8, le);
                    return v >= 1 && v <= 8 ? (int)v : 1;
                }
            }
            return 1;
        }
        p += 2 + len;
    }
    return 1;
}

// width x height from the header of a PNG, JPEG, GIF or WebP (false: other format or not found), so a huge
// picture is refused before ffprobe decodes it (QImageReader::size() did not decode either)
static bool header_size(const std::string &path, long long &w, long long &h) {
    std::string d;
    if (!read_file(path, d, 512 * 1024) || d.size() < 30) return false;
    auto b = [&](size_t k) -> uint32_t { return k < d.size() ? (unsigned char)d[k] : 0; };
    auto be16 = [&](size_t k) { return b(k) << 8 | b(k + 1); };
    auto le16 = [&](size_t k) { return b(k) | b(k + 1) << 8; };
    if (d.compare(0, 8, "\x89PNG\r\n\x1a\n") == 0) {
        w = (long long)(be16(16) << 16 | be16(18));
        h = (long long)(be16(20) << 16 | be16(22));
        return true;
    }
    if (d.compare(0, 4, "GIF8") == 0) { w = le16(6); h = le16(8); return true; }
    if (d.compare(0, 4, "RIFF") == 0 && d.compare(8, 4, "WEBP") == 0) {
        if (d.compare(12, 4, "VP8 ") == 0) { w = le16(26) & 0x3FFF; h = le16(28) & 0x3FFF; return true; }
        if (d.compare(12, 4, "VP8L") == 0) {
            uint32_t v = b(21) | b(22) << 8 | b(23) << 16 | b(24) << 24;
            w = (v & 0x3FFF) + 1;
            h = (v >> 14 & 0x3FFF) + 1;
            return true;
        }
        if (d.compare(12, 4, "VP8X") == 0) {
            w = (b(24) | b(25) << 8 | b(26) << 16) + 1;
            h = (b(27) | b(28) << 8 | b(29) << 16) + 1;
            return true;
        }
        return false;
    }
    if (b(0) == 0xFF && b(1) == 0xD8) {
        size_t p = 2;
        while (p + 9 < d.size() && b(p) == 0xFF) {
            uint32_t mk = b(p + 1);
            if (mk == 0xD8 || (mk >= 0xD0 && mk <= 0xD7) || mk == 0x01 || mk == 0xFF) { p += mk == 0xFF ? 1 : 2; continue; }
            if (mk >= 0xC0 && mk <= 0xCF && mk != 0xC4 && mk != 0xC8 && mk != 0xCC) {
                h = be16(p + 5);
                w = be16(p + 7);
                return true;
            }
            if (mk == 0xDA || mk == 0xD9) break;
            p += 2 + be16(p + 2);
        }
    }
    return false;
}

static bool image_codec(const std::string &c) {
    static const char *ok[] = {"mjpeg", "png", "apng", "webp", "gif", "bmp", "tiff", "svg", "av1", "jpegxl", "jpeg2000", "qoi",
                               "pbm", "pgm", "ppm", "pam", "targa", "xbm", "xpm", "pcx", "sgi", "sunrast", "dds", "exr",
                               "radiance_hdr", "psd", "hevc"};
    for (auto *x : ok) if (c == x) return true;
    return false;
}

static std::string avatar_png(const std::string &src, const std::string &dst) {
    struct stat st;
    if (stat(src.c_str(), &st) != 0) return fmt("[Errno %d] %s: '%s'", errno, strerror(errno), src.c_str());
    if ((long long)st.st_size > AVATAR_MAX_FILE) return "too large";
    if (!S_ISREG(st.st_mode)) return "unreadable";
    long long hw = 0, hh = 0;
    if (header_size(src, hw, hh) && hw > 0 && hh > 0 && hw * hh > AVATAR_MAX_PIXELS) return "too large";
    // "file:" keeps ffmpeg from reading a path as an option or a protocol
    Run pr = sh({"ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries", "stream=codec_name,width,height", "-of",
                 "default=noprint_wrappers=1", "file:" + src},
                30);
    std::string codec;
    long long w = 0, h = 0;
    for (auto &l : lines(pr.out)) {
        if (starts(l, "codec_name=")) codec = l.substr(11);
        else if (starts(l, "width=")) w = strtoll(l.c_str() + 6, nullptr, 10);
        else if (starts(l, "height=")) h = strtoll(l.c_str() + 7, nullptr, 10);
    }
    if (pr.rc != 0 || !image_codec(codec) || w <= 0 || h <= 0) return "unreadable";
    if (w * h > AVATAR_MAX_PIXELS) return "too large";
    bool svg = codec == "svg";
    // decode at the final size: min side AVATAR_PX (a vector picture is drawn at that size, also upwards)
    double k = (double)AVATAR_PX / (double)std::min(w, h);
    long long W = w, H = h;
    if (k < 1 || svg) {
        W = std::max(1LL, std::llround(w * k));
        H = std::max(1LL, std::llround(h * k));
    }
    int orient = codec == "mjpeg" ? jpeg_orientation(src) : 1;
    static const char *turn[] = {"", "", "hflip", "hflip,vflip", "vflip", "transpose=0", "transpose=1", "transpose=3", "transpose=2"};
    bool swap = orient >= 5;
    long long FW = swap ? H : W, FH = swap ? W : H, side = std::min(FW, FH);
    std::string vf = svg || (W == w && H == h) ? "" : fmt("scale=%lld:%lld:flags=bicubic,", W, H);
    if (orient > 1) vf += std::string(turn[orient]) + ",";
    vf += fmt("crop=%lld:%lld:%lld:%lld", side, side, (FW - side) / 2, (FH - side) / 2);
    std::string tmp = dst + ".tmp";
    std::vector<std::string> a{"ffmpeg", "-nostdin", "-v", "error", "-y"};
    if (codec == "mjpeg") a.push_back("-noautorotate");
    if (svg) { a.insert(a.end(), {"-width", std::to_string(W), "-height", std::to_string(H)}); }
    a.insert(a.end(), {"-i", "file:" + src, "-frames:v", "1", "-vf", vf, "-c:v", "png", "-f", "image2pipe", "file:" + tmp});
    Run r = sh(a, 60);
    struct stat ts;
    if (r.rc != 0 || stat(tmp.c_str(), &ts) != 0 || ts.st_size == 0) {
        unlink(tmp.c_str());
        return access(dirname(dst).c_str(), W_OK) != 0 ? "write failed" : "unreadable";
    }
    // never a half-written picture at the path the login screen reads
    if (rename(tmp.c_str(), dst.c_str()) != 0)
        return fmt("[Errno %d] %s: '%s' -> '%s'", errno, strerror(errno), tmp.c_str(), dst.c_str());
    return "";
}

Json set_avatar(const std::string &path0) {
    std::string path = replace_all(path0, "file://", "");
    std::string dst = expand_user("~/.face.icon");
    std::string e = avatar_png(path, dst);
    if (!e.empty()) return Json::obj({{"ok", false}, {"msg", e}});
    // AccountsService (SDDM/lock screen); works without root for one's own account
    sh({"busctl", "--system", "call", "org.freedesktop.Accounts", fmt("/org/freedesktop/Accounts/User%u", (unsigned)getuid()),
        "org.freedesktop.Accounts.User", "SetIconFile", "s", dst},
       20);
    return Json::obj({{"ok", true}, {"avatar", dst}});
}

Json set_realname(const std::string &name) {
    int rc = sh({"busctl", "--system", "call", "org.freedesktop.Accounts", fmt("/org/freedesktop/Accounts/User%u", (unsigned)getuid()),
                 "org.freedesktop.Accounts.User", "SetRealName", "s", name},
                60).rc;
    return Json::obj({{"ok", rc == 0}});
}

// ---- CLI table
static Json missing(const char *f) { return err(std::string("TypeError: ") + f + "() missing a required argument"); }

SB_FN("accounts.me", [](const Json &) -> Json { return me(); });
SB_FN("accounts.set_avatar", [](const Json &a) -> Json {
    if (a.size() < 1) return missing("set_avatar");
    if (!a[size_t{0}].is_str()) return err("AttributeError: object has no attribute 'replace'");
    return set_avatar(a[size_t{0}].s());
});
SB_FN("accounts.set_realname", [](const Json &a) -> Json {
    if (a.size() < 1) return missing("set_realname");
    return a[size_t{0}].is_str() ? set_realname(a[size_t{0}].s()) : Json::obj({{"ok", false}});   // non-str argv: sh() gives 127
});

} // namespace ds::settings::sb::accounts
