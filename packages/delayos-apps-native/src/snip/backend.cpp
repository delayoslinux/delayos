// 하는 일: 캡처 도구(C++) 뒷단 — backend.h 의 설명을 보세요. 파이썬 snip/main.py 와 같은 결과를 내요.
// 부르는 곳: src/snip/main.cpp, src/snip/overlay.cpp.
#include "backend.h"
#include "../common/syskit.h"
#include "core/dbus.h"
#include "core/loop.h"
#include "core/proc.h"
#include "wl/wl.h"
#include <algorithm>
#include <cmath>
#include <csetjmp>
#include <cstdio>
#include <ctime>
#include <jpeglib.h>
#include <png.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/epoll.h>

namespace snip {
using namespace ds;

namespace {
int g_n = 0;
bool g_grabbed = false;
std::string run_dir() { return sk::runtime_dir(); }

pixman_image_t *new_img(int w, int h) { return pixman_image_create_bits(PIXMAN_a8r8g8b8, w, h, nullptr, w * 4); }
Img wrap(pixman_image_t *p) { return p ? std::make_shared<picture::Image>(p) : nullptr; }

// premultiplied BGRA (little-endian a8r8g8b8) -> straight RGBA; opaque = no pixel with alpha < 255
void unpremul(const Img &img, std::vector<uint8_t> &out, bool &opaque) {
    int w = img->w(), h = img->h();
    int stride = pixman_image_get_stride(img->img);
    auto *base = reinterpret_cast<const uint8_t *>(pixman_image_get_data(img->img));
    out.resize(size_t(w) * h * 4);
    opaque = true;
    for (int y = 0; y < h; y++) {
        const uint32_t *row = reinterpret_cast<const uint32_t *>(base + size_t(y) * stride);
        uint8_t *o = &out[size_t(y) * w * 4];
        for (int x = 0; x < w; x++) {
            uint32_t p = row[x];
            uint8_t a = p >> 24, r = p >> 16, g = p >> 8, b = p;
            if (a != 255) {
                opaque = false;
                if (a) { r = uint8_t(std::min(255, r * 255 / a)); g = uint8_t(std::min(255, g * 255 / a)); b = uint8_t(std::min(255, b * 255 / a)); }
            }
            o[0] = r; o[1] = g; o[2] = b; o[3] = a;
            o += 4;
        }
    }
}

void png_mem(png_structp p, png_bytep d, png_size_t n) {
    static_cast<std::string *>(png_get_io_ptr(p))->append(reinterpret_cast<const char *>(d), n);
}
void png_noflush(png_structp) {}

int on_windows(sd_bus_message *m, void *, sd_bus_error *);
std::function<void(std::vector<Win>)> g_win_cb;
bool g_bus_ready = false;
sd_bus_slot *g_obj = nullptr;
const sd_bus_vtable SNIP_VT[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("windows", "s", "", on_windows, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_VTABLE_END};
int on_windows(sd_bus_message *m, void *, sd_bus_error *) {
    const char *s = "[]";
    sd_bus_message_read(m, "s", &s);
    std::vector<Win> out;
    bool ok = false;
    sk::Json j = sk::Json::parse(s ? s : "[]", &ok);
    if (ok)
        for (auto &e : j.items())
            out.push_back({float(e["x"].d()), float(e["y"].d()), float(e["w"].d()), float(e["h"].d()), e["caption"].str()});
    if (g_win_cb) { auto cb = std::move(g_win_cb); g_win_cb = nullptr; cb(std::move(out)); }
    return sd_bus_reply_method_return(m, "");
}

const char *KWIN_SCRIPT =
    "var out = [];\n"
    "var list = workspace.stackingOrder;\n"
    "for (var i = list.length - 1; i >= 0; --i) {\n"
    "    var w = list[i];\n"
    // our own overlay layers (one per screen) are windows too: skipped by pid (PID is put in by windows()).
    // The script name differs from the Python one ("delay-snip"): KWin kept running that older text under the same name
    "    if (!w.normalWindow || w.minimized || w.pid == PID || String(w.resourceClass).toLowerCase() == \"org.delayos.snip\") continue;\n"
    "    if (w.desktops && w.desktops.length && w.desktops.indexOf(workspace.currentDesktop) < 0) continue;\n"
    "    var g = w.frameGeometry;\n"
    "    out.push({x: g.x, y: g.y, w: g.width, h: g.height, caption: String(w.caption)});\n"
    "}\n"
    "callDBus(\"org.delayos.Snip\", \"/snip\", \"org.delayos.Snip\", \"windows\", JSON.stringify(out));\n";
// The whole workspace straight from KWin (org.kde.KWin.ScreenShot2.CaptureWorkspace into a pipe): no spectacle
// process (a Qt app, about 0.2 s warm and 0.5 s cold before the picture) and no PNG round trip. KWin answers only
// a program whose desktop file lists the interface (org.delayos.SnipCapture.desktop); anything else (an older
// KWin, a refusal, a short read) falls back to spectacle. DELAYSNIP_SPECTACLE=1 forces spectacle.
struct KwGrab {
    std::function<void(bool, Img)> done;
    std::vector<uint8_t> data;
    uint32_t w = 0, h = 0, stride = 0, fmt = 0;
    bool reply = false, eof = false, failed = false, fin = false;
    int rfd = -1, watch = -1;
    sd_bus_slot *slot = nullptr;
    void finish() {
        if (fin || !(failed || (reply && eof))) return;
        fin = true;
        if (watch >= 0) { Loop::get().unwatch(watch); watch = -1; }
        if (rfd >= 0) { close(rfd); rfd = -1; }
        if (slot) { sd_bus_slot_unref(slot); slot = nullptr; }
        pixman_format_code_t pf = fmt == 4 ? PIXMAN_x8r8g8b8 : (fmt == 5 || fmt == 6) ? PIXMAN_a8r8g8b8
                                : fmt == 16 ? PIXMAN_x8b8g8r8 : (fmt == 17 || fmt == 18) ? PIXMAN_a8b8g8r8 : pixman_format_code_t(0);
        if (failed || !pf || !w || !h || stride < w * 4 || data.size() < size_t(stride) * h) { done(false, nullptr); return; }
        pixman_image_t *src = pixman_image_create_bits(pf, int(w), int(h), reinterpret_cast<uint32_t *>(data.data()), int(stride));
        pixman_image_t *out = new_img(int(w), int(h));
        if (src && out) pixman_image_composite32(PIXMAN_OP_SRC, src, nullptr, out, 0, 0, 0, 0, 0, 0, int(w), int(h));
        if (src) pixman_image_unref(src);
        std::vector<uint8_t>().swap(data);
        done(out != nullptr, wrap(out));
    }
};

int kw_reply(sd_bus_message *m, void *ud, sd_bus_error *) {
    auto *g = static_cast<std::shared_ptr<KwGrab> *>(ud);
    std::shared_ptr<KwGrab> k = *g;
    delete g;
    if (sd_bus_message_is_method_error(m, nullptr)) { k->failed = true; k->finish(); return 0; }
    if (sd_bus_message_enter_container(m, 'a', "{sv}") >= 0) {
        while (sd_bus_message_enter_container(m, 'e', "sv") > 0) {
            const char *key = nullptr;
            sd_bus_message_read(m, "s", &key);
            uint32_t *dst = !key ? nullptr : !strcmp(key, "width") ? &k->w : !strcmp(key, "height") ? &k->h
                          : !strcmp(key, "stride") ? &k->stride : !strcmp(key, "format") ? &k->fmt : nullptr;
            if (!dst || sd_bus_message_read(m, "v", "u", dst) < 0) sd_bus_message_skip(m, "v");
            sd_bus_message_exit_container(m);
        }
        sd_bus_message_exit_container(m);
    }
    k->reply = true;
    k->finish();
    return 0;
}

bool grab_kwin(std::function<void(bool, Img)> done) {
    if (getenv("DELAYSNIP_SPECTACLE")) return false;
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) < 0) return false;
    auto k = std::make_shared<KwGrab>();
    k->done = std::move(done);
    k->rfd = fds[0];
    fcntl(k->rfd, F_SETFL, O_NONBLOCK);
    auto *ud = new std::shared_ptr<KwGrab>(k);
    int r = sd_bus_call_method_async(bus::session(), &k->slot, "org.kde.KWin", "/org/kde/KWin/ScreenShot2", "org.kde.KWin.ScreenShot2",
                                     "CaptureWorkspace", kw_reply, ud, "a{sv}h", 2, "include-cursor", "b", 0, "native-resolution", "b", 1, fds[1]);
    close(fds[1]);   // sd-bus sent its own copy: EOF comes when KWin closes its end
    if (r < 0) { delete ud; close(fds[0]); k->rfd = -1; return false; }
    std::weak_ptr<KwGrab> wk = k;
    k->watch = Loop::get().watch(k->rfd, EPOLLIN, [wk](uint32_t) {
        auto k = wk.lock();
        if (!k) return;
        uint8_t buf[65536];
        for (;;) {
            ssize_t n = read(k->rfd, buf, sizeof buf);
            if (n > 0) { k->data.insert(k->data.end(), buf, buf + n); continue; }
            if (n == 0) k->eof = true;
            else if (errno != EAGAIN && errno != EINTR) k->failed = true;
            break;
        }
        k->finish();
    });
    // the reply's shared_ptr (ud) and the watch keep it alive; a hung KWin: give up after 5 s
    Loop::get().after(5000, [k] { if (!k->fin) { k->failed = true; k->finish(); } });
    return true;
}
} // namespace

static void grab_spectacle(std::function<void(Img, std::string)> done);

void grab(int delay_ms, std::function<void(Img, std::string)> done) {
    Loop::get().after(std::max(0, delay_ms), [done] {
        if (grab_kwin([done](bool ok, Img img) {
                if (!ok) { grab_spectacle(done); return; }
                g_grabbed = true;
                done(img, "");
            })) return;
        grab_spectacle(done);
    });
}

static void grab_spectacle(std::function<void(Img, std::string)> done) {
    {
        std::string path = run_dir() + "/delay-snip-full-" + std::to_string(++g_n) + ".png";
        auto fin = std::make_shared<bool>(false);
        proc::Options o;
        o.on_exit = [path, done, fin](int code) {
            *fin = true;
            if (code < 0) { done(nullptr, sk::tr("화면을 캡처하지 못했어요")); return; }
            // decoded off the loop: the overlay waits for the picture, the loop does not
            picture::load_async(path, 0, 0, picture::Fit::Fit, [path, done](picture::Ptr img) {
                unlink(path.c_str());     // the picture is in memory now: the file in $XDG_RUNTIME_DIR (RAM) goes
                if (!img || img->w() <= 0) { done(nullptr, sk::tr("화면을 캡처하지 못했어요")); return; }
                g_grabbed = true;
                done(img, "");
                for (int ms : {1500, 6000, 15000}) Loop::get().after(ms, [] { forget_temps(); });
            });
        };
        pid_t pid = proc::spawn({"spectacle", "-b", "-n", "-f", "-o", path}, std::move(o));
        if (pid > 0) Loop::get().after(15000, [pid, fin] { if (!*fin) proc::kill(pid, 9); });
    }
}

Img crop(const Img &src, float x, float y, float w, float h, const std::vector<Pt> &poly) {
    if (!src) return nullptr;
    // QRectF::toAlignedRect, intersected with the picture
    int x0 = int(std::floor(x)), y0 = int(std::floor(y)), x1 = int(std::ceil(x + w)), y1 = int(std::ceil(y + h));
    x0 = std::max(x0, 0); y0 = std::max(y0, 0); x1 = std::min(x1, src->w()); y1 = std::min(y1, src->h());
    if (x1 <= x0 || y1 <= y0) return nullptr;
    int cw = x1 - x0, ch = y1 - y0;
    pixman_image_t *out = new_img(cw, ch);
    if (!out) return nullptr;
    if (poly.size() > 2) {
        std::vector<Pt> p;
        p.reserve(poly.size());
        for (auto &q : poly) p.push_back({q.x - x0, q.y - y0});
        Canvas c(out, 1.f);
        c.image_in_polygon(src->img, float(-x0), float(-y0), p);
    } else {
        pixman_image_composite32(PIXMAN_OP_SRC, src->img, nullptr, out, x0, y0, 0, 0, 0, 0, cw, ch);
    }
    return wrap(out);
}

Img compose(const Img &src, const std::vector<Stroke> &strokes, const float cr[4]) {
    if (!src) return nullptr;
    int w = src->w(), h = src->h();
    pixman_image_t *img = new_img(w, h);
    if (!img) return nullptr;
    pixman_image_composite32(PIXMAN_OP_SRC, src->img, nullptr, img, 0, 0, 0, 0, 0, 0, w, h);
    if (!strokes.empty()) {
        Canvas c(img, 1.f);
        for (auto &s : strokes) {
            if (s.pts.empty() || s.tool == "__crop__") continue;   // a crop step of the history, not ink
            bool hl = s.tool == "highlighter";
            std::vector<Pt> pts = s.pts;
            if (pts.size() == 1) pts.push_back({pts[0].x + .1f, pts[0].y});
            c.stroke(pts, s.width, hl ? s.color.with_alpha(.4f) : s.color, hl ? Cap::Square : Cap::Round, hl ? Blend::Multiply : Blend::Over);
        }
    }
    Img res = wrap(img);
    if (cr && cr[2] > 0 && cr[3] > 0) return crop(res, cr[0], cr[1], cr[2], cr[3], {});
    return res;
}

std::string png(const Img &img, int level) {
    std::string out;
    if (!img || img->w() <= 0) return out;
    std::vector<uint8_t> px;
    bool opaque;
    unpremul(img, px, opaque);
    int w = img->w(), h = img->h();
    png_structp p = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop info = p ? png_create_info_struct(p) : nullptr;
    if (!p || !info) { png_destroy_write_struct(&p, &info); return {}; }
    if (setjmp(png_jmpbuf(p))) { png_destroy_write_struct(&p, &info); return {}; }
    out.reserve(size_t(w) * h);
    png_set_write_fn(p, &out, png_mem, png_noflush);
    png_set_compression_level(p, level);
    if (level == 0) png_set_filter(p, 0, PNG_FILTER_NONE);
    png_set_IHDR(p, info, w, h, 8, opaque ? PNG_COLOR_TYPE_RGB : PNG_COLOR_TYPE_RGBA, PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_write_info(p, info);
    if (opaque) png_set_filler(p, 0, PNG_FILLER_AFTER);
    for (int y = 0; y < h; y++) png_write_row(p, &px[size_t(y) * w * 4]);
    png_write_end(p, nullptr);
    png_destroy_write_struct(&p, &info);
    return out;
}

namespace {
struct JErr { jpeg_error_mgr pub; jmp_buf jb; };
void jerr_exit(j_common_ptr c) { longjmp(reinterpret_cast<JErr *>(c->err)->jb, 1); }
}
bool save_jpeg(const Img &img, const std::string &path, int quality) {
    if (!img) return false;
    std::vector<uint8_t> px;
    bool opaque;
    unpremul(img, px, opaque);
    FILE *f = fopen(path.c_str(), "wb");
    if (!f) return false;
    jpeg_compress_struct c;
    JErr e;
    c.err = jpeg_std_error(&e.pub);
    e.pub.error_exit = jerr_exit;
    if (setjmp(e.jb)) { jpeg_destroy_compress(&c); fclose(f); unlink(path.c_str()); return false; }
    jpeg_create_compress(&c);
    jpeg_stdio_dest(&c, f);
    c.image_width = img->w(); c.image_height = img->h();
    c.input_components = 4; c.in_color_space = JCS_EXT_RGBA;
    jpeg_set_defaults(&c);
    jpeg_set_quality(&c, quality, TRUE);
    jpeg_start_compress(&c, TRUE);
    while (c.next_scanline < c.image_height) {
        JSAMPROW row = &px[size_t(c.next_scanline) * img->w() * 4];
        jpeg_write_scanlines(&c, &row, 1);
    }
    jpeg_finish_compress(&c);
    jpeg_destroy_compress(&c);
    return fclose(f) == 0;
}

bool save_file(const Img &img, const std::string &path, int level) {
    std::string low = sk::lower(path);
    if (sk::ends(low, ".jpg") || sk::ends(low, ".jpeg")) return save_jpeg(img, path);
    std::string data = png(img, level);
    return !data.empty() && sk::write_file(path, data, 0644);
}

void to_clipboard(const std::string &bytes) {
    if (!bytes.empty()) Wl::get().set_clipboard_items({{"image/png", bytes}});
}

std::string pictures_dir() {
    // user-dirs.dirs: XDG_PICTURES_DIR="$HOME/사진" (userdirs.py; $HOME alone counts as unset)
    std::string s = sk::read_file(sk::config_home() + "/user-dirs.dirs");
    for (auto &l : sk::lines(s)) {
        std::string t = sk::strip(l);
        if (!sk::starts(t, "XDG_PICTURES_DIR=")) continue;
        std::string v = t.substr(17);
        if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
        if (sk::starts(v, "$HOME")) v = sk::home() + v.substr(5);
        while (v.size() > 1 && v.back() == '/') v.pop_back();
        if (!v.empty() && v != sk::home()) return v;
    }
    return sk::home() + "/Pictures";
}

std::string auto_path() {
    std::string pd = pictures_dir(), base = sk::basename(pd);
    bool ko = base == "사진" || base == "그림";
    std::string d = pd + (ko ? "/스크린샷" : "/Screenshots");
    if (!sk::mkdirs(d) && !sk::is_dir(d)) return "";
    char name[128];
    time_t t = time(nullptr);
    struct tm tm;
    localtime_r(&t, &tm);
    strftime(name, sizeof name, ko ? "스크린샷 %Y-%m-%d %H%M%S" : "Screenshot %Y-%m-%d %H%M%S", &tm);
    std::string p = d + "/" + name + ".png";
    for (int n = 2; sk::exists(p); n++) p = d + "/" + name + " (" + std::to_string(n) + ").png";
    return p;
}

std::string folder_label() {
    std::string base = sk::basename(pictures_dir());
    auto names = sk::split(sk::tr("내 파일|바탕 화면|문서|다운로드|사진|음악|동영상"), '|');
    std::string label = (base == "Pictures" || base == "사진" || base == "그림") ? (names.size() == 7 ? names[4] : "사진") : base;
    return label + " › " + ((base == "사진" || base == "그림") ? "스크린샷" : "Screenshots");
}

void windows(std::function<void(std::vector<Win>)> done) {
    sd_bus *bus = bus::session();
    if (!bus) { done({}); return; }
    if (!g_bus_ready) {
        if (sd_bus_add_object_vtable(bus, &g_obj, "/snip", "org.delayos.Snip", SNIP_VT, nullptr) < 0) { done({}); return; }
        sd_bus_request_name_async(bus, nullptr, "org.delayos.Snip", 0, nullptr, nullptr);
        g_bus_ready = true;
    }
    g_win_cb = std::move(done);
    bus::kwin_script("delay-snip-native", sk::replace_all(KWIN_SCRIPT, "PID", std::to_string(getpid())), [](bool ok) {
        if (!ok && g_win_cb) { auto cb = std::move(g_win_cb); g_win_cb = nullptr; cb({}); }
    });
    Loop::get().after(1500, [] { bus::kwin_script_unload("delay-snip-native"); });
}

void forget_temps() {
    sd_bus *bus = bus::session();
    if (!bus) return;
    std::string pat = run_dir() + "/delay-snip-*";
    sd_bus_call_method_async(bus, nullptr, "org.kde.ActivityManager", "/ActivityManager/Resources/Scoring",
                             "org.kde.ActivityManager.ResourcesScoring", "DeleteStatsForResource", nullptr, nullptr,
                             "sss", ":any", ":any", pat.c_str());
}

void on_quit() {
    if (!g_grabbed) return;
    forget_temps();
    if (sd_bus *bus = bus::session()) sd_bus_flush(bus);
    // KActivities may store the last grab a few seconds after we are gone: once more 8 s from now
    proc::detach({"sh", "-c", "sleep 8; exec qdbus6 org.kde.ActivityManager /ActivityManager/Resources/Scoring "
                              "org.kde.ActivityManager.ResourcesScoring.DeleteStatsForResource :any :any \"$1\"",
                  "sh", run_dir() + "/delay-snip-*"});
}
} // namespace snip
