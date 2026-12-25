// 하는 일: 모니터마다 배경 그림 (layer-shell 맨 아래 층). 설정 앱이 고른 그림(delayosrc [Appearance] Wallpaper),
//          없으면 Plasma 설정의 그림, 없으면 DelayOrbit → DelaySignal. 그림 꾸러미에서는 화면보다 작지 않은 가장 작은
//          그림을 고르고(어두운 테마면 images_dark), JPEG 는 DCT 축소로 화면 크기 가까이에서 바로 풀어요.
//          그린 뒤에는 풀어 둔 그림을 버려요 (메모리에 남는 건 화면 버퍼뿐). 설정이 바뀌면 그 자리에서 다시 그려요.
// 부르는 곳: desktop::start (init phase 1).
#include "desktop/desktop.h"
#include "bus/bus.h"
#include "core/config.h"
#include "core/log.h"
#include "core/loop.h"
#include "monitor/monitor.h"
#include "search/ime.h"
#include "settings/fswatch.h"
#include "settings/settings.h"
#include "ui/surface.h"
#include "ui/theme.h"
#include <cmath>
#include <csetjmp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <linux/input-event-codes.h>
#include <malloc.h>
#include <sys/stat.h>
#include <jpeglib.h>
#include <png.h>
#if __has_include("core/module.h")
#include "core/module.h"
#define DS_S1_HOOKS 1
#endif

namespace ds::desktop {
namespace {
bool is_dir(const std::string &p) { struct stat st; return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode); }
bool is_file(const std::string &p) { struct stat st; return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode); }
bool image_ext(const char *n) {
    const char *d = strrchr(n, '.');
    return d && (!strcasecmp(d, ".jpg") || !strcasecmp(d, ".jpeg") || !strcasecmp(d, ".png"));
}
std::string home() { const char *h = getenv("HOME"); return h ? h : ""; }

// Plasma's own choice (appletsrc [Containments][N][Wallpaper][org.kde.image][General] Image=), first containment
std::string plasma_image() {
    std::string p = settings::config_dir() + "/plasma-org.kde.plasma.desktop-appletsrc";
    FILE *f = fopen(p.c_str(), "re");
    if (!f) return {};
    char line[1024];
    bool in = false;
    std::string out;
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '[') { in = strstr(line, "][Wallpaper][org.kde.image][General]") != nullptr; continue; }
        if (in && !strncmp(line, "Image=", 6)) {
            out = line + 6;
            while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
            break;
        }
    }
    fclose(f);
    return out;
}

// the configured wallpaper as a package folder or an image file ("" = none of them exists)
std::string configured() {
    std::string v = config::get("delayosrc", "Appearance", "Wallpaper");
    if (v.empty()) v = plasma_image();
    if (!v.compare(0, 7, "file://")) v.erase(0, 7);
    while (v.size() > 1 && v.back() == '/') v.pop_back();
    if (!v.empty() && v.find('/') == std::string::npos) {   // Plasma 6 names a package by its id
        for (auto d : {home() + "/.local/share/wallpapers/", std::string("/usr/share/wallpapers/")})
            if (is_dir(d + v)) { v = d + v; break; }
    }
    if (!v.empty() && (is_dir(v) || is_file(v))) return v;
    for (auto d : {"/usr/share/wallpapers/DelayOrbit", "/usr/share/wallpapers/DelaySignal"})   // DT-01
        if (is_dir(d)) return d;
    return {};
}

// smallest picture that still covers w x h (fewer bytes to decode), else the biggest
std::string pick(const std::string &folder, int w, int h) {
    DIR *d = opendir(folder.c_str());
    if (!d) return {};
    std::string best_cover, best_any;
    long cover_area = 0, any_area = -1;
    while (dirent *e = readdir(d)) {
        if (e->d_name[0] == '.' || !image_ext(e->d_name)) continue;
        int iw = 0, ih = 0;
        long a = sscanf(e->d_name, "%dx%d", &iw, &ih) == 2 ? long(iw) * ih : 1;
        if (iw >= w && ih >= h && (cover_area == 0 || a < cover_area)) { cover_area = a; best_cover = e->d_name; }
        if (a > any_area) { any_area = a; best_any = e->d_name; }
    }
    closedir(d);
    const std::string &n = best_cover.empty() ? best_any : best_cover;
    return n.empty() ? std::string() : folder + "/" + n;
}

// ---- decoding -----------------------------------------------------------------------------------
struct JErr { jpeg_error_mgr pub; jmp_buf jb; };
void jerr_exit(j_common_ptr c) { longjmp(reinterpret_cast<JErr *>(c->err)->jb, 1); }

// JPEG at the smallest DCT scale (1/8 … 1) that still covers w x h; x8r8g8b8 straight from libjpeg-turbo
pixman_image_t *decode_jpeg(FILE *f, int w, int h) {
    jpeg_decompress_struct cinfo;
    JErr err;
    pixman_image_t *volatile img = nullptr;
    cinfo.err = jpeg_std_error(&err.pub);
    err.pub.error_exit = jerr_exit;
    if (setjmp(err.jb)) {
        jpeg_destroy_decompress(&cinfo);
        if (img) pixman_image_unref(img);
        return nullptr;
    }
    jpeg_create_decompress(&cinfo);
    jpeg_stdio_src(&cinfo, f);
    jpeg_read_header(&cinfo, TRUE);
    double need = std::max(double(w) / cinfo.image_width, double(h) / cinfo.image_height);
    unsigned denom = 1;
    for (unsigned d : {8u, 4u, 2u}) if (1.0 / d >= need) { denom = d; break; }
    cinfo.scale_num = 1;
    cinfo.scale_denom = denom;
    cinfo.out_color_space = JCS_EXT_BGRX;   // = PIXMAN_x8r8g8b8 on little-endian
    cinfo.dct_method = JDCT_ISLOW;
    jpeg_start_decompress(&cinfo);
    img = pixman_image_create_bits(PIXMAN_x8r8g8b8, int(cinfo.output_width), int(cinfo.output_height), nullptr, 0);
    if (!img) longjmp(err.jb, 1);
    auto *base = reinterpret_cast<uint8_t *>(pixman_image_get_data(img));
    int stride = pixman_image_get_stride(img);
    while (cinfo.output_scanline < cinfo.output_height) {
        JSAMPROW row = base + size_t(cinfo.output_scanline) * size_t(stride);
        jpeg_read_scanlines(&cinfo, &row, 1);
    }
    jpeg_finish_decompress(&cinfo);
    jpeg_destroy_decompress(&cinfo);
    return img;
}

pixman_image_t *decode_png(const std::string &path) {
    png_image p;
    memset(&p, 0, sizeof p);
    p.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_file(&p, path.c_str())) return nullptr;
    p.format = PNG_FORMAT_BGRA;
    pixman_image_t *img = pixman_image_create_bits(PIXMAN_a8r8g8b8, int(p.width), int(p.height), nullptr, 0);
    if (!img) { png_image_free(&p); return nullptr; }
    auto *px = reinterpret_cast<uint8_t *>(pixman_image_get_data(img));
    int stride = pixman_image_get_stride(img);
    if (!png_image_finish_read(&p, nullptr, px, stride, nullptr)) { pixman_image_unref(img); return nullptr; }
    for (uint32_t y = 0; y < p.height; y++) {   // pixman wants premultiplied alpha
        uint8_t *r = px + size_t(y) * size_t(stride);
        for (uint32_t x = 0; x < p.width; x++, r += 4)
            if (r[3] != 255) { r[0] = uint8_t(r[0] * r[3] / 255); r[1] = uint8_t(r[1] * r[3] / 255); r[2] = uint8_t(r[2] * r[3] / 255); }
    }
    return img;
}

void on_change();

// ---- one background surface per screen ---------------------------------------------------------
class Backdrop : public Surface {
public:
    explicit Backdrop(Output *o) : Surface([o] {
        LayerSpec s;
        s.layer = LayerSpec::Background;
        s.anchor = LayerSpec::AnchorTop | LayerSpec::AnchorBottom | LayerSpec::AnchorLeft | LayerSpec::AnchorRight;
        s.exclusive = -1;                 // the whole screen, under the bar
        s.keyboard = LayerSpec::KbOnDemand;   // typing on the empty desktop (DT-08)
        // "desktop": KWin makes a layer surface of this namespace a desktop window. Its Overview (Task View) draws the
        // desktop windows behind the window grid; under any other name that area stayed black (final ISO test 37)
        s.ns = "desktop";
        s.static_content = true;          // shm freed once KWin has the picture (8–33 MB per screen)
        s.output = o;
        return s;
    }()) {
        backdrop_drop(this, true);
        ime::attach(this, [] { return icons_edit_field(); });   // G18: Hangul into a rename the New menu opened
        show();
    }
    ~Backdrop() override { ime::detach(this); backdrop_drop(this, false); }
    void paint(Canvas &c, const Rect &) override {
        int W = c.px(float(w_)), H = c.px(float(h_));
        uint64_t t0 = Loop::now_us();
        file_ = wallpaper_file(W, H, theme::get().dark);
        if (file_.empty() || !draw_cover(file_, c.image(), W, H))
            c.fill_src(Rect{0, 0, float(w_), float(h_)}, Color::rgb(0x1C1C1F));
        LOGD("wallpaper %s %dx%d in %llu us", file_.c_str(), W, H, (unsigned long long)(Loop::now_us() - t0));
        malloc_trim(0);   // the decoder's buffers go back to the system at once (one wallpaper paint per change)
        desktop_ready();
    }
    // The login splash (ksplash) waits for the stage "desktop", which plasmashell used to send when its
    // desktop was drawn; without it the splash stays up for its full timeout. Sent once, after the first
    // wallpaper is drawn (the commit follows in this same loop turn).
    static void desktop_ready() {
        static bool sent;
        if (sent) return;
        sent = true;
        sd_bus_call_method_async(bus::session(), nullptr, "org.kde.KSplash", "/KSplash", "org.kde.KSplash", "setStage",
                                 nullptr, nullptr, "s", "desktop");
    }
    // settings changed: repaint only when this screen would show another picture
    void recheck() {
        if (!visible() || w_ == 0) return;
        int W = int(std::lround(w_ * scale_)), H = int(std::lround(h_ * scale_));
        if (wallpaper_file(W, H, theme::get().dark) != file_) invalidate();
    }
    void keyboard_enter() override { keyboard_back(); }   // M13
    void pointer_button(uint32_t b, bool pressed, float x, float y) override {
        if (pressed && b == BTN_RIGHT) desktop_menu(output(), x, y);
        else if (b == BTN_LEFT) { if (pressed) empty_press(output(), x, y); else empty_release(); }
    }
    void pointer_motion(float x, float y) override { empty_motion(x, y); }   // the selection box while the button is held
    void key(const KeyEvent &e) override {
        if (icons_key(e)) return;   // an open rename (started from this wallpaper's menu) gets the keys
        if (e.pressed && e.utf8[0] && uint8_t(e.utf8[0]) >= 0x20 && e.utf8[0] != 0x7f && !e.ctrl && !e.alt && !e.super)
            type_to_search(e.utf8);
    }
private:
    std::string file_;
};

monitor::PerOutput<Backdrop> *g_screens;
}
void backdrop_ime_update() { if (g_screens) g_screens->each([](Backdrop &b) { ime::update(&b); }); }
namespace {
void on_change() { if (g_screens) g_screens->each([](Backdrop &b) { b.recheck(); }); }
} // namespace

std::string wallpaper_file(int w, int h, bool dark) {
    std::string v = configured();
    if (v.empty() || !is_dir(v)) return v;
    if (dark && is_dir(v + "/contents/images_dark")) {
        std::string f = pick(v + "/contents/images_dark", w, h);
        if (!f.empty()) return f;
    }
    std::string f = pick(v + "/contents/images", w, h);
    return f.empty() ? pick(v, w, h) : f;
}

// DT-03 previews on: a JPEG/PNG shown as itself, fitted (aspect kept) and centred in a px x px square.
// JPEG decodes at 1/2..1/8 in the DCT, so even a 12 MP photo costs a few ms; big PNGs are skipped.
pixman_image_t *thumbnail(const std::string &path, int px) {
    struct stat st;
    if (px < 8 || stat(path.c_str(), &st) || !S_ISREG(st.st_mode)) return nullptr;
    FILE *f = fopen(path.c_str(), "rbe");
    if (!f) return nullptr;
    unsigned char magic[4] = {};
    size_t n = fread(magic, 1, 4, f);
    pixman_image_t *src = nullptr;
    if (n >= 2 && magic[0] == 0xFF && magic[1] == 0xD8 && st.st_size <= 40 << 20) { rewind(f); src = decode_jpeg(f, px, px); fclose(f); }
    else { fclose(f); if (n == 4 && magic[0] == 0x89 && magic[1] == 'P' && st.st_size <= 6 << 20) src = decode_png(path); }
    if (!src) return nullptr;
    int sw = pixman_image_get_width(src), sh = pixman_image_get_height(src);
    double k = std::min(double(px) / sw, double(px) / sh);
    if (k > 1) k = 1;                                    // small pictures stay pixel-exact
    int w = std::max(1, int(std::lround(sw * k))), h = std::max(1, int(std::lround(sh * k)));
    pixman_image_t *dst = pixman_image_create_bits(PIXMAN_a8r8g8b8, px, px, nullptr, 0);
    if (!dst) { pixman_image_unref(src); return nullptr; }
    pixman_transform_t t;
    pixman_transform_init_scale(&t, pixman_double_to_fixed(1 / k), pixman_double_to_fixed(1 / k));
    pixman_image_set_transform(src, &t);
    if (k < 1) {   // box-filtered downscale: no aliasing in fine detail (bilinear alone skips pixels)
        int np = 0;
        pixman_fixed_t *fp = pixman_filter_create_separable_convolution(&np, pixman_double_to_fixed(1 / k), pixman_double_to_fixed(1 / k),
                                                                         PIXMAN_KERNEL_IMPULSE, PIXMAN_KERNEL_IMPULSE,
                                                                         PIXMAN_KERNEL_BOX, PIXMAN_KERNEL_BOX, 4, 4);
        pixman_image_set_filter(src, PIXMAN_FILTER_SEPARABLE_CONVOLUTION, fp, np);
        free(fp);
    }
    pixman_image_composite32(PIXMAN_OP_SRC, src, nullptr, dst, 0, 0, 0, 0, (px - w) / 2, (px - h) / 2, w, h);
    pixman_image_unref(src);
    return dst;
}

bool draw_cover(const std::string &path, pixman_image_t *dst, int w, int h) {
    FILE *f = fopen(path.c_str(), "rbe");
    if (!f) return false;
    unsigned char magic[4] = {};
    size_t n = fread(magic, 1, 4, f);
    pixman_image_t *src = nullptr;
    if (n >= 2 && magic[0] == 0xFF && magic[1] == 0xD8) { rewind(f); src = decode_jpeg(f, w, h); fclose(f); }
    else { fclose(f); if (n == 4 && magic[0] == 0x89 && magic[1] == 'P') src = decode_png(path); }
    if (!src) { LOGE("cannot decode wallpaper %s", path.c_str()); return false; }
    int sw = pixman_image_get_width(src), sh = pixman_image_get_height(src);
    // fill mode 2 (scaled and cropped): cover the screen, centred, aspect kept
    double k = std::max(double(w) / sw, double(h) / sh);
    double ox = (sw - w / k) / 2, oy = (sh - h / k) / 2;
    pixman_transform_t t;
    pixman_transform_init_identity(&t);
    t.matrix[0][0] = pixman_double_to_fixed(1 / k);
    t.matrix[1][1] = pixman_double_to_fixed(1 / k);
    t.matrix[0][2] = pixman_double_to_fixed(ox);
    t.matrix[1][2] = pixman_double_to_fixed(oy);
    pixman_image_set_transform(src, &t);
    pixman_image_set_filter(src, k == 1.0 ? PIXMAN_FILTER_NEAREST : PIXMAN_FILTER_BILINEAR, nullptr, 0);
    pixman_image_set_repeat(src, PIXMAN_REPEAT_PAD);
    pixman_image_composite32(PIXMAN_OP_SRC, src, nullptr, dst, 0, 0, 0, 0, 0, 0, w, h);
    pixman_image_unref(src);
    return true;
}

void start() {
    static bool started;
    if (started) return;
    started = true;
    g_screens = new monitor::PerOutput<Backdrop>();   // lives as long as the shell
    settings::desktop_changed.connect(on_change);   // delayosrc [Appearance] Wallpaper (Settings)
    theme::changed.connect(on_change);              // dark ↔ light: images_dark
    fswatch::add(settings::config_dir(), "plasma-org.kde.plasma.desktop-appletsrc", on_change, 100);
    icons_start();
}

#ifdef DS_S1_HOOKS
static init::Reg reg(1, start);
#endif
}
