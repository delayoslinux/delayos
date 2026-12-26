// 하는 일: 개인 설정·배경·색 페이지의 공용 부품 구현이에요: 겉모습 상태 읽기, 배경 사진 해독(JPEG/WebP/PNG), 바탕 화면 미리보기, 레이아웃 카드, 모드 타일, 사진 격자, 강조색 격자.
// 부르는 곳: personalisation.cpp, background.cpp, colours.cpp, system.cpp (make_preview_thumb). 이 파일은 페이지를 등록하지 않아요.
// Port of components/Appearance.qml, PreviewThumb.qml, LayoutCard.qml, FileDialogShim.qml.
// 주의(성능): 배경 그림은 필요한 크기로만 줄여서 뒤 스레드에서 읽어요. 원래 크기로 UI 스레드에서 읽으면 화면이 멈칫해요. 페이지를 떠나면 다 놓아 줘요.
#include "../s6appear.h"
#include <csetjmp>
#include <cstring>
#include <cstdio>
#include <ctime>
#include <jpeglib.h>
#include <map>
#include <webp/decode.h>

namespace ds::settings {
namespace s6 {

const Accent kAccents[11] = {{"블루", 0x4D6BFE}, {"스카이", 0x2D8CD8}, {"틸", 0x1E9E9A}, {"그린", 0x2FA66A}, {"앰버", 0xE6A817}, {"오렌지", 0xF07A2E},
                             {"레드", 0xE0464E}, {"핑크", 0xD9488B}, {"바이올렛", 0x9A5CD0}, {"인디고", 0x6B5BD6}, {"그레이", 0x7A7F8A}};

Color accent_of(const std::string &hex, Color fb) {
    if (hex.size() != 7 || hex[0] != '#') return fb;
    char *e = nullptr;
    unsigned long v = strtoul(hex.c_str() + 1, &e, 16);
    return e && !*e ? Color::rgb(uint32_t(v)) : fb;
}
static Color mix(Color a, Color b, float k) {
    auto m = [k](uint8_t x, uint8_t y) { return uint8_t(x + (y - x) * k + .5f); };
    return {m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), 255};
}
static Color darker(Color a, float f) { return {uint8_t(a.r / f), uint8_t(a.g / f), uint8_t(a.b / f), a.a}; }
static Color rgbaf(float r, float g, float b, float a) { return {uint8_t(r * 255 + .5f), uint8_t(g * 255 + .5f), uint8_t(b * 255 + .5f), uint8_t(a * 255 + .5f)}; }

// ---------------------------------------------------------------- Look (Appearance.qml)
static bool is_image_path(const std::string &w) {
    static const char *ext[] = {".png", ".jpg", ".jpeg", ".webp", ".svg", ".bmp", ".gif", ".avif", ".jxl"};
    std::string l = sk::lower(w);
    for (auto *e : ext) if (sk::ends(l, e)) return true;
    return false;
}
Json Look::cur() const {
    std::string w = st["wallpaper"].str();
    for (size_t i = 0; i < walls.size(); i++) {
        const Json &x = walls[i];
        if (x["id"].str() == w || x["day"].str() == w || x["night"].str() == w) return x;
    }
    // a picture of the person's own is in no list; a file inside a wallpaper package belongs to that package
    for (size_t i = 0; i < walls.size(); i++) {
        std::string id = walls[i]["id"].str();
        if (!id.empty() && id[0] == '/' && w.compare(0, id.size() + 1, id + "/") == 0) return walls[i];
    }
    if (!w.empty() && w[0] == '/' && is_image_path(w)) {
        size_t sl = w.rfind('/');
        return Json::obj({{"id", w}, {"name", w.substr(sl + 1)}, {"day", w}, {"night", w}, {"own", true}});
    }
    return walls.size() ? walls[size_t{0}] : Json();
}
std::string Look::thumb(const Json &w, bool dark) { return w.is_null() ? std::string() : w[dark ? "night" : "day"].str(); }
std::string Look::mode_label() const {
    std::string m = st["mode"].str();
    return m == "light" ? tr("라이트") : m == "auto" ? tr("자동(일몰)") : tr("다크");
}
Color Look::accent() const { return accent_of(st["accent"].str(), theme::get().accent); }
bool dark_for(const std::string &m) {
    if (m == "dark") return true;
    if (m != "auto") return false;
    time_t t = time(nullptr);
    struct tm tmv;
    localtime_r(&t, &tmv);
    return tmv.tm_hour < 7 || tmv.tm_hour >= 18;
}
bool Look::dark_now() const { return dark_for(st["mode"].str()); }
void apply_mode_now(const std::string &mode) {
    bool dark = dark_for(mode);
    // Light <-> dark: KWin holds the picture of the screen for a moment and then cross-fades to the new one, so
    // this window, the other apps, the window frames, the dock and the wallpaper change together. Without this
    // call plasma-apply-colorscheme starts the same effect later with a 300 ms hold, when this window has already
    // been repainted: the window flipped at once and everything else about 0.35 s after it (7800X3D PC,
    // 2026-12-25). The first start() wins, later ones are ignored while the effect runs. 200 ms: the colour
    // scheme, the frames (delay-shell-layout sync-look) and the other apps were through after about 150 ms.
    // 주의(성능): 이 호출을 빼면 설정 창만 먼저 바뀌고 나머지는 0.35초 늦게 따라와요. 반드시 다시 그리기 전에 불러요.
    if (dark != theme::get().dark)
        sk::run({"busctl", "--user", "--timeout=1", "call", "org.kde.KWin", "/org/kde/KWin/BlendChanges",
                 "org.kde.KWin.BlendChanges", "start", "i", "200"}, 2);
    const_cast<theme::T &>(theme::get()).dark = dark;
    theme::changed.emit();
}
void apply_accent_now(Color c) {
    const_cast<theme::T &>(theme::get()).accent = c;
    theme::changed.emit();
}

static void load_look_ctx(Ctx *ctx, std::weak_ptr<bool> life, Look *into, std::function<void()> done) {
    struct Got { int n = 0; Json st, walls; bool has_st = false, has_walls = false; };
    auto got = std::make_shared<Got>();
    auto fin = [got, life, into, done] {
        if (++got->n < 2 || !life.lock()) return;
        if (got->has_st) into->st = got->st;
        if (got->has_walls) into->walls = got->walls;
        if (done) done();
    };
    ctx->call("appearance.state", Json::arr(), [got, fin](const Json &r) { if (!r.has("error") && r.is_obj()) { got->st = r; got->has_st = true; } fin(); });
    ctx->call("appearance.wallpapers", Json::arr(), [got, fin](const Json &r) { if (r.is_arr()) { got->walls = r; got->has_walls = true; } fin(); });
}
void load_look(Page *p, Look *into, std::function<void()> done) { load_look_ctx(p->ctx, p->life(), into, std::move(done)); }

// ---------------------------------------------------------------- pictures
namespace {
struct JErr { jpeg_error_mgr pub; jmp_buf jb; };
void jerr_exit(j_common_ptr c) { longjmp(reinterpret_cast<JErr *>(c->err)->jb, 1); }
void jerr_quiet(j_common_ptr, int) {}

pixman_image_t *new_img(int w, int h) { return pixman_image_create_bits(PIXMAN_a8r8g8b8, w, h, nullptr, 0); }

// cover size: the picture scaled so that it fills w x h (the PreserveAspectCrop of the QML)
void cover_dims(int iw, int ih, int w, int h, int &cw, int &ch) {
    double k = std::max(double(w) / iw, double(h) / ih);
    cw = std::max(w, int(iw * k + .999));
    ch = std::max(h, int(ih * k + .999));
}
// BGRA bytes bilinearly to dw x dh
pixman_image_t *resize_to(const uint8_t *src, int sw, int sh, int dw, int dh) {
    pixman_image_t *o = new_img(dw, dh);
    auto *dst = reinterpret_cast<uint8_t *>(pixman_image_get_data(o));
    int ds = pixman_image_get_stride(o);
    for (int y = 0; y < dh; y++) {
        float fy = (y + .5f) * sh / dh - .5f;
        int y0 = std::clamp(int(std::floor(fy)), 0, sh - 1), y1 = std::min(y0 + 1, sh - 1);
        float ty = std::clamp(fy - y0, 0.f, 1.f);
        for (int x = 0; x < dw; x++) {
            float fx = (x + .5f) * sw / dw - .5f;
            int x0 = std::clamp(int(std::floor(fx)), 0, sw - 1), x1 = std::min(x0 + 1, sw - 1);
            float tx = std::clamp(fx - x0, 0.f, 1.f);
            for (int ch = 0; ch < 4; ch++) {
                float a = src[(size_t(y0) * sw + x0) * 4 + ch] * (1 - tx) + src[(size_t(y0) * sw + x1) * 4 + ch] * tx;
                float b = src[(size_t(y1) * sw + x0) * 4 + ch] * (1 - tx) + src[(size_t(y1) * sw + x1) * 4 + ch] * tx;
                dst[size_t(y) * ds + x * 4 + ch] = uint8_t(a * (1 - ty) + b * ty + .5f);
            }
        }
    }
    return o;
}
// opaque BGRA picture of cover size (>= w x h) from a JPEG; the decoder scales by 1/2, 1/4, 1/8 while it reads (fast)
pixman_image_t *dec_jpeg(const std::string &path, int w, int h) {
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) return nullptr;
    jpeg_decompress_struct ci;
    JErr je;
    ci.err = jpeg_std_error(&je.pub);
    je.pub.error_exit = jerr_exit;
    je.pub.emit_message = jerr_quiet;
    std::vector<uint8_t> buf;
    if (setjmp(je.jb)) { jpeg_destroy_decompress(&ci); fclose(f); return nullptr; }
    jpeg_create_decompress(&ci);
    jpeg_stdio_src(&ci, f);
    jpeg_read_header(&ci, TRUE);
    int cw, ch;
    cover_dims(int(ci.image_width), int(ci.image_height), w, h, cw, ch);
    int den = 1;
    for (int d : {8, 4, 2}) if (int(ci.image_width) / d >= cw && int(ci.image_height) / d >= ch) { den = d; break; }
    ci.scale_num = 1;
    ci.scale_denom = unsigned(den);
    ci.out_color_space = JCS_EXT_BGRA;
    jpeg_start_decompress(&ci);
    int sw = int(ci.output_width), sh = int(ci.output_height);
    buf.resize(size_t(sw) * sh * 4);
    while (ci.output_scanline < ci.output_height) {
        JSAMPROW row = buf.data() + size_t(ci.output_scanline) * sw * 4;
        jpeg_read_scanlines(&ci, &row, 1);
    }
    jpeg_finish_decompress(&ci);
    jpeg_destroy_decompress(&ci);
    fclose(f);
    return resize_to(buf.data(), sw, sh, cw, ch);
}
pixman_image_t *dec_webp(const std::string &path, int w, int h) {
    std::string data = sk::read_file(path);
    if (data.empty()) return nullptr;
    WebPDecoderConfig cfg;
    if (!WebPInitDecoderConfig(&cfg) || WebPGetFeatures(reinterpret_cast<const uint8_t *>(data.data()), data.size(), &cfg.input) != VP8_STATUS_OK) return nullptr;
    int cw, ch;
    cover_dims(cfg.input.width, cfg.input.height, w, h, cw, ch);
    pixman_image_t *o = new_img(cw, ch);
    cfg.options.use_scaling = 1;
    cfg.options.scaled_width = cw;
    cfg.options.scaled_height = ch;
    cfg.output.colorspace = MODE_bgrA;          // premultiplied BGRA = pixman a8r8g8b8 (little endian)
    cfg.output.is_external_memory = 1;
    cfg.output.u.RGBA.rgba = reinterpret_cast<uint8_t *>(pixman_image_get_data(o));
    cfg.output.u.RGBA.stride = pixman_image_get_stride(o);
    cfg.output.u.RGBA.size = size_t(cfg.output.u.RGBA.stride) * ch;
    if (WebPDecode(reinterpret_cast<const uint8_t *>(data.data()), data.size(), &cfg) != VP8_STATUS_OK) { pixman_image_unref(o); return nullptr; }
    return o;
}
pixman_image_t *dec_png(const std::string &path, int w, int h) {
    uint8_t hd[24];
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) return nullptr;
    size_t n = fread(hd, 1, 24, f);
    fclose(f);
    if (n < 24) return nullptr;
    int iw = int(hd[16] << 24 | hd[17] << 16 | hd[18] << 8 | hd[19]), ih = int(hd[20] << 24 | hd[21] << 16 | hd[22] << 8 | hd[23]);
    if (iw <= 0 || ih <= 0) return nullptr;
    int cw, ch;
    cover_dims(iw, ih, w, h, cw, ch);
    return icon::load_file(path.c_str(), cw, ch);
}
// the middle w x h of a cover picture, with rounded corners (alpha from the corner circle)
pixman_image_t *finish(pixman_image_t *src, int w, int h, int r) {
    if (!src) return nullptr;
    int sw = pixman_image_get_width(src), sh = pixman_image_get_height(src);
    pixman_image_t *o = new_img(w, h);
    auto *d = reinterpret_cast<uint8_t *>(pixman_image_get_data(o));
    auto *s = reinterpret_cast<uint8_t *>(pixman_image_get_data(src));
    int ds = pixman_image_get_stride(o), ss = pixman_image_get_stride(src);
    int ox = std::max(0, (sw - w) / 2), oy = std::max(0, (sh - h) / 2);
    for (int y = 0; y < h && y + oy < sh; y++) memcpy(d + size_t(y) * ds, s + size_t(y + oy) * ss + size_t(ox) * 4, size_t(std::min(w, sw - ox)) * 4);
    pixman_image_unref(src);
    r = std::min(r, std::min(w, h) / 2);
    for (int y = 0; y < r; y++)
        for (int x = 0; x < r; x++) {
            float dist = std::hypot(r - x - .5f, r - y - .5f);
            float cov = std::clamp(r - dist + .5f, 0.f, 1.f);
            if (cov >= 1) continue;
            int xs[2] = {x, w - 1 - x}, ys[2] = {y, h - 1 - y};
            for (int xi : xs) for (int yi : ys) {
                uint8_t *p = d + size_t(yi) * ds + size_t(xi) * 4;
                for (int c = 0; c < 4; c++) p[c] = uint8_t(p[c] * cov + .5f);
            }
        }
    return o;
}
pixman_image_t *decode_wall(const std::string &path, int w, int h, int r) {
    std::string l = sk::lower(path);
    pixman_image_t *img = nullptr;
    if (sk::ends(l, ".jpg") || sk::ends(l, ".jpeg")) img = dec_jpeg(path, w, h);
    else if (sk::ends(l, ".webp")) img = dec_webp(path, w, h);
    else if (sk::ends(l, ".png")) img = dec_png(path, w, h);
    return finish(img, w, h, r);
}

struct Ent {
    pixman_image_t *img = nullptr;
    bool loading = false, failed = false;
    uint64_t used = 0;
    std::map<void *, std::function<void()>> waiters;
};
std::map<std::string, Ent> g_cache;
uint64_t g_tick = 0;

void evict() {
    while (g_cache.size() > 64) {
        auto old = g_cache.end();
        for (auto it = g_cache.begin(); it != g_cache.end(); ++it)
            if (!it->second.loading && (old == g_cache.end() || it->second.used < old->second.used)) old = it;
        if (old == g_cache.end()) return;
        if (old->second.img) pixman_image_unref(old->second.img);
        g_cache.erase(old);
    }
}
} // namespace

void wall_cache_trim() {
    for (auto it = g_cache.begin(); it != g_cache.end();) {
        if (it->second.loading) { ++it; continue; }
        if (it->second.img) pixman_image_unref(it->second.img);
        it = g_cache.erase(it);
    }
}

pixman_image_t *WallPaint::get(Widget *w, const std::string &path, int pw, int ph, int pr) {
    if (path.empty() || pw <= 0 || ph <= 0) return nullptr;
    std::string key = path + "|" + std::to_string(pw) + "x" + std::to_string(ph) + "r" + std::to_string(pr);
    Ent &e = g_cache[key];
    e.used = ++g_tick;
    if (e.img) return e.img;
    if (e.failed) return nullptr;
    std::weak_ptr<bool> l = life;
    e.waiters[w] = [l, w] { if (l.lock()) w->update(); };
    if (e.loading) return nullptr;
    e.loading = true;
    auto out = std::make_shared<pixman_image_t *>(nullptr);
    sk::work::run([out, path, pw, ph, pr] { *out = decode_wall(path, pw, ph, pr); },
                  [out, key] {
                      auto it = g_cache.find(key);
                      if (it == g_cache.end()) { if (*out) pixman_image_unref(*out); return; }
                      Ent &x = it->second;
                      x.loading = false;
                      x.img = *out;
                      x.failed = !*out;
                      auto ws = std::move(x.waiters);
                      x.waiters.clear();
                      for (auto &kv : ws) kv.second();
                      evict();
                  });
    return nullptr;
}

// ---------------------------------------------------------------- PreviewThumb
void PreviewThumb::draw(Canvas &c, WallPaint &wp, Widget *w, const Rect &r, float radius, const std::string &wall, bool dark, Color accent,
                        bool taskbar, bool win) {
    c.round(r, radius, dark ? Color::rgb(0x16283C) : Color::rgb(0xDCE8F0));
    if (pixman_image_t *img = wp.get(w, wall, c.px(r.w), c.px(r.h), c.px(radius))) c.image(img, r.x, r.y);
    if (win) {
        Rect wr{r.x + r.w * .2f, r.y + r.h * .15f, r.w * .6f, r.h * .55f};
        float u = wr.w / 100;
        float rr = std::max(2.f, r.w * .012f);
        c.round(wr, rr, dark ? Color::rgb(0x1E2028) : Color::rgb(0xF3F3F5));
        c.border(wr, rr, 1, dark ? Color::white(.08f) : Color::black(.08f));
        for (int i = 0; i < 4; i++) {
            float y = u * (i == 0 ? 7 : 9 + i * 7), ww = u * (i == 0 ? 18 : 16), hh = u * 2.4f;
            c.round({wr.x + u * 5, wr.y + y, ww, hh}, hh / 2, i == 0 ? accent : (dark ? Color::rgb(0x4A4E58) : Color::rgb(0xC9CCD3)));
        }
        Color rowc = dark ? Color::rgb(0x2A2D36) : Color::rgb(0xFFFFFF), bar = dark ? Color::rgb(0xC8CBD2) : Color::rgb(0xC2C2C8);
        for (int k = 0; k < 2; k++) {
            Rect rw{wr.x + u * 33, wr.y + u * (k == 0 ? 8 : 23), u * 60, u * 12};
            c.round(rw, u * 1.5f, rowc);
            if (!dark) c.border(rw, u * 1.5f, 1, Color::rgb(0xE9E9EC));
            float bh = rw.h * .2f;
            c.round({rw.x + rw.w * .08f, rw.y + (rw.h - bh) / 2, rw.w * .45f, bh}, bh / 2, bar);
            if (k == 0) {
                float th = rw.h * .42f, tw = rw.w * .16f;
                Rect tr{rw.x + rw.w - rw.w * .06f - tw, rw.y + (rw.h - th) / 2, tw, th};
                c.round(tr, th / 2, accent);
                c.round({tr.x + tr.w - 1 - (th - 2), tr.y + 1, th - 2, th - 2}, (th - 2) / 2, Color::rgb(0xFFFFFF));
            } else {
                float th = rw.h * .42f, tw = rw.w * .22f;
                c.round({rw.x + rw.w - rw.w * .06f - tw, rw.y + (rw.h - th) / 2, tw, th}, 1, accent);
            }
        }
    }
    auto icons = [&](const Rect &bar, float size, float gap) {
        float total = 6 * size + 5 * gap, x = bar.x + (bar.w - total) / 2, y = bar.y + (bar.h - size) / 2;
        for (int i = 0; i < 6; i++) { c.round({x + i * (size + gap), y, size, size}, size * .22f, i == 0 ? accent : (dark ? Color::rgb(0x6B7280) : Color::rgb(0xAEB4BE))); }
    };
    float bh = r.h * .08f;
    if (!taskbar) {
        Rect d{r.x + r.w * .2f, r.y + r.h - r.h * .04f - bh, r.w * .6f, bh};
        c.round(d, bh * .25f, dark ? rgbaf(.05f, .08f, .12f, .75f) : Color::white(.7f));
        icons(d, r.h * .05f, bh * .3f);
    } else {
        Rect bar{r.x, r.y + r.h - bh, r.w, bh};
        c.push_clip(bar);
        c.round({r.x, bar.y, r.w, bh + radius * 2}, radius, dark ? rgbaf(.05f, .08f, .12f, .8f) : Color::white(.75f));
        c.pop_clip();
        icons(bar, r.h * .045f, bh * .35f);
    }
}
void PreviewThumb::paint(Canvas &c, const Rect &) {
    Color ac = has_accent ? accent : theme::get().accent;
    if (!auto_mode) { draw(c, wp_, this, rect, radius, wallpaper, dark, ac, taskbar, show_window); return; }
    draw(c, wp_, this, rect, radius, wallpaper, false, ac, taskbar, show_window);
    c.push_clip({rect.x + rect.w / 2, rect.y, rect.w / 2, rect.h});
    draw(c, wp_, this, rect, radius, wallpaper_dark, true, ac, taskbar, show_window);
    c.pop_clip();
}

// make_preview_thumb(ctx, w, h): loads the look itself; follows light/dark and the accent at paint time
namespace {
class LiveThumb : public PreviewThumb {
public:
    Look look;
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
    int sig = -1;
    LiveThumb(Ctx *ctx, float w, float h) : PreviewThumb(w, h) {
        radius = theme::T::rMd;
        load_look_ctx(ctx, alive, &look, [this] { sync(); update(); });
        sig = theme::changed.connect([this] { sync(); update(); });
    }
    ~LiveThumb() override { theme::changed.disconnect(sig); }
    void sync() {
        dark = theme::get().dark;
        taskbar = look.taskbar();
        wallpaper = Look::thumb(look.cur(), dark);
        has_accent = false;
    }
    void paint(Canvas &c, const Rect &r) override { sync(); PreviewThumb::paint(c, r); }
};
} // namespace

// ---------------------------------------------------------------- LayoutCard
static bool activate_key(const KeyEvent &e) {
    return e.pressed && !e.repeat && (e.sym == 0xff0d || e.sym == 0x20 || e.sym == 0xff8d);
}
LayoutCard::~LayoutCard() { if (pic_) pixman_image_unref(pic_); }
bool LayoutCard::on_key(const KeyEvent &e) {
    if (activate_key(e)) { if (clicked) clicked(); return true; }
    return false;
}
void LayoutCard::paint(Canvas &c, const Rect &) {
    const auto &t = theme::get();
    Color acc = t.accent;
    Color base = selected ? mix(t.dark ? t.cardHover() : Color::rgb(0xFFFFFF), acc, .10f) : (hovered() ? t.cardHover() : t.card());
    c.round(rect, theme::T::rMd, base);
    c.border(rect, theme::T::rMd, selected ? 1.5f : 1, selected ? t.accentBorder() : (t.dark ? Color::white(.05f) : Color::rgb(0xE9E9EC)));
    Rect pic{rect.x + 8, rect.y + 8, rect.w - 16, 86};
    int pw = c.px(pic.w), ph = c.px(pic.h);
    uint32_t key = (uint32_t(acc.r) << 16 | uint32_t(acc.g) << 8 | acc.b) ^ uint32_t(pw * 31 + ph);
    if (!pic_ || key != pic_key_ || pw != pic_w_ || ph != pic_h_) {
        if (pic_) pixman_image_unref(pic_);
        pic_ = new_img(pw, ph);
        pic_key_ = key; pic_w_ = pw; pic_h_ = ph;
        auto *d = reinterpret_cast<uint8_t *>(pixman_image_get_data(pic_));
        int ds = pixman_image_get_stride(pic_);
        Color c0 = darker(acc, 3.4f), c1 = darker(acc, 1.2f);
        for (int y = 0; y < ph; y++) {
            Color k = mix(c0, c1, ph > 1 ? float(y) / (ph - 1) : 0.f);
            for (int x = 0; x < pw; x++) { uint8_t *p = d + size_t(y) * ds + x * 4; p[0] = k.b; p[1] = k.g; p[2] = k.r; p[3] = 255; }
        }
        int r = c.px(theme::T::rMd);
        for (int y = 0; y < r; y++)
            for (int x = 0; x < r; x++) {
                float cov = std::clamp(r - std::hypot(r - x - .5f, r - y - .5f) + .5f, 0.f, 1.f);
                if (cov >= 1) continue;
                int xs[2] = {x, pw - 1 - x}, ys[2] = {y, ph - 1 - y};
                for (int xi : xs) for (int yi : ys) { uint8_t *p = d + size_t(yi) * ds + xi * 4; for (int q = 0; q < 4; q++) p[q] = uint8_t(p[q] * cov + .5f); }
            }
    }
    c.image(pic_, pic.x, pic.y);
    c.round({pic.x + (pic.w - 84) / 2, pic.y + 13, 84, 46}, theme::T::rXs, Color::rgb(0xEFEDF1));
    Color pill = mix(acc, Color::rgb(0xFFFFFF), .42f);
    if (!taskbar) c.round({pic.x + (pic.w - 66) / 2, pic.y + 66, 66, 10}, theme::T::rXs, pill);
    if (split) c.round({pic.x + pic.w - 6 - 24, pic.y + 66, 24, 10}, theme::T::rXs, pill);
    if (taskbar) {
        Rect bar{pic.x, pic.y + pic.h - 12, pic.w, 12};
        Color tb = rgbaf(.03f, .03f, .06f, .88f);
        c.push_clip(bar);
        c.round({bar.x, bar.y - 6, bar.w, 12 + 6 + theme::T::rMd}, theme::T::rMd, tb);
        c.pop_clip();
        float x0 = bar.x + (bar.w - (5 * 4 + 4 * 4)) / 2;
        for (int i = 0; i < 5; i++) c.round({x0 + i * 8, bar.y + 4, 4, 4}, 2, Color::rgb(0xEEEEF1));
        c.round({bar.x + bar.w - 7 - 11, bar.y + 4.5f, 11, 3}, 1.5f, Color::rgb(0xEEEEF1));
    }
    Text tx;
    tx.str = label;
    tx.size = 13;
    if (selected) tx.weight = Weight::SemiBold;
    const TextLayout &l = tx.at(c.scale(), rect.w - 12);
    float ty = rect.y + 94 + (rect.h - 94 - l.height()) / 2 - 1;
    c.text(l, rect.x + (rect.w - l.width()) / 2, ty + l.ascent(), t.text1());
    if (focus_visible()) theme::focus_ring(c, rect, theme::T::rMd + 3, 1.f);
}

// ---------------------------------------------------------------- ModeTile
bool ModeTile::on_key(const KeyEvent &e) {
    if (activate_key(e)) { if (clicked) clicked(); return true; }
    return false;
}
void ModeTile::paint(Canvas &c, const Rect &) {
    const auto &t = theme::get();
    Rect a{rect.x, rect.y, 120, 74};
    Rect in = selected ? a.inset(3) : a;
    float rad = selected ? 5.f : 7.f;
    if (mode == "auto") {
        PreviewThumb::draw(c, wp_, this, in, rad, wall_day, false, accent, taskbar, true);
        c.push_clip({in.x + in.w / 2, in.y, in.w / 2, in.h});
        PreviewThumb::draw(c, wp_, this, in, rad, wall_night, true, accent, taskbar, true);
        c.pop_clip();
    } else {
        bool d = mode == "dark";
        PreviewThumb::draw(c, wp_, this, in, rad, d ? wall_night : wall_day, d, accent, taskbar, true);
    }
    if (selected) c.border(a, theme::T::rSm, 2, t.accentBorder());
    else if (hovered()) c.round(a, theme::T::rSm, Color::white(.07f));
    Text tx;
    tx.str = label;
    tx.size = 12;
    if (selected) tx.weight = Weight::SemiBold;
    const TextLayout &l = tx.at(c.scale(), rect.w);
    c.text(l, rect.x + 2, rect.y + 74 + 7 + l.ascent(), selected ? t.text1() : t.text2());
    if (focus_visible()) theme::focus_ring(c, a, theme::T::rSm + 3, 1.f);
}

// ---------------------------------------------------------------- WallGrid
Size WallGrid::measure(float w) {
    int cols = cols_for(w), n = int(walls.size());
    if (!n) return {w, 0};
    float cw = std::floor((w - 12.f * (cols - 1)) / cols), th = std::round(cw * 10 / 16);
    int rows = (n + cols - 1) / cols;
    return {w, rows * th + (rows - 1) * 10.f};
}
Rect WallGrid::tile(int i) const {
    int cols = cols_for(rect.w);
    float cw = std::floor((rect.w - 12.f * (cols - 1)) / cols), th = std::round(cw * 10 / 16);
    return {rect.x + (i % cols) * (cw + 12), rect.y + (i / cols) * (th + 10), cw, th};
}
int WallGrid::index_at(float x, float y) const {
    for (int i = 0; i < int(walls.size()); i++) if (tile(i).contains(x, y)) return i;
    return -1;
}
void WallGrid::on_click(float x, float y, int b) {
    int i = index_at(x, y);
    if (b == 0x110 && i >= 0 && picked) picked(walls[size_t(i)]["id"].str());
}
bool WallGrid::on_key(const KeyEvent &e) {
    if (!e.pressed) return false;
    int n = int(walls.size());
    if (!n) return false;
    int cols = cols_for(rect.w);
    if (key_ < 0) key_ = 0;
    if (e.sym == 0xff51) key_ = std::max(0, key_ - 1);
    else if (e.sym == 0xff53) key_ = std::min(n - 1, key_ + 1);
    else if (e.sym == 0xff52) key_ = std::max(0, key_ - cols);
    else if (e.sym == 0xff54) key_ = std::min(n - 1, key_ + cols);
    else if (activate_key(e)) { if (picked) picked(walls[size_t(key_)]["id"].str()); return true; }
    else return false;
    update();
    return true;
}
void WallGrid::paint(Canvas &c, const Rect &) {
    const auto &t = theme::get();
    for (int i = 0; i < int(walls.size()); i++) {
        Rect r = tile(i);
        const Json &w = walls[size_t(i)];
        bool sel = w["id"].str() == selected_id;
        Rect in = sel ? r.inset(4) : r;
        float rad = sel ? theme::T::rSm - 4.f : theme::T::rSm;
        c.round(in, rad, t.card2());
        if (pixman_image_t *img = wp_.get(this, w[dark ? "night" : "day"].str(), c.px(in.w), c.px(in.h), c.px(rad))) c.image(img, in.x, in.y);
        if (sel) c.border(r, theme::T::rSm, 2, t.accent);
        else if (i == hot_) c.round(r, theme::T::rSm, Color::white(.10f));
        if (focus_visible() && i == key_) theme::focus_ring(c, r, theme::T::rSm + 3, 1.f);
    }
}

// ---------------------------------------------------------------- AccentGrid
bool AccentGrid::on_key(const KeyEvent &e) {
    if (!e.pressed) return false;
    if (e.sym == 0xff51) key_ = std::max(0, key_ - 1);
    else if (e.sym == 0xff53) key_ = std::min(kAccentCount - 1, key_ + 1);
    else if (e.sym == 0xff52) key_ = std::max(0, key_ - 6);
    else if (e.sym == 0xff54) key_ = std::min(kAccentCount - 1, key_ + 6);
    else if (activate_key(e)) { if (picked) picked(key_); return true; }
    else return false;
    update();
    return true;
}
void AccentGrid::paint(Canvas &c, const Rect &) {
    const auto &t = theme::get();
    for (int i = 0; i < kAccentCount; i++) {
        Rect r = tile(i);
        Color col = Color::rgb(kAccents[i].rgb);
        bool cur = i == current;
        if (hot_ == i && !cur) r = r.inset(-1.2f);
        c.round(r, theme::T::rSm, col);
        if (cur) {
            c.border(r, theme::T::rSm, 2, t.dark ? Color::rgb(0xFFFFFF) : Color::rgb(0x1B1B1F));
            c.border(r.inset(2), theme::T::rXs, 2, t.card());
            float mx = std::max({col.r, col.g, col.b}) / 255.f, mn = std::min({col.r, col.g, col.b}) / 255.f;
            draw_glyph(c, "check", r.x + r.w / 2, r.y + r.h / 2, 16, (mx + mn) / 2 > .62f ? Color::rgb(0x1A1A1A) : Color::rgb(0xFFFFFF));
        }
        if (focus_visible() && i == key_) theme::focus_ring(c, tile(i), theme::T::rSm + 3, 1.f);
    }
}

// ---------------------------------------------------------------- Flow
Size Flow::measure(float avail) {
    float x = 0, y = 0, rowh = 0, maxw = 0;
    for (Widget *k : children()) {
        if (!k->visible) continue;
        Size s = preferred(k, avail);
        if (x > 0 && x + s.w > avail) { y += rowh + vgap; x = 0; rowh = 0; }
        x += s.w + hgap;
        rowh = std::max(rowh, s.h);
        maxw = std::max(maxw, x - hgap);
    }
    return {maxw, y + rowh};
}
void Flow::arrange() {
    float x = 0, y = 0, rowh = 0;
    for (Widget *k : children()) {
        if (!k->visible) continue;
        Size s = preferred(k, rect.w);
        if (x > 0 && x + s.w > rect.w) { y += rowh + vgap; x = 0; rowh = 0; }
        k->place({rect.x + x, rect.y + y, s.w, s.h});
        x += s.w + hgap;
        rowh = std::max(rowh, s.h);
    }
}

// ---------------------------------------------------------------- image picker
void pick_image(Page *p, std::function<void(const std::string &)> cb) {
    portal::ChooserOptions o;
    o.title = tr("사진 선택");
    o.current_folder = sk::home() + "/Pictures";
    o.filters = {{tr("이미지 (*.png *.jpg *.jpeg *.webp *.avif *.jxl *.svg)"), {"*.png", "*.jpg", "*.jpeg", "*.webp", "*.avif", "*.jxl", "*.svg"}}};
    portal::choose_file(o, p->guard([cb](std::vector<std::string> uris) {
        if (uris.empty()) return;
        std::string path = portal::uri_to_path(uris[0]);
        if (!path.empty()) cb(path);
    }));
}
} // namespace s6

ui::Widget *make_preview_thumb(Ctx *ctx, float w, float h) { return new s6::LiveThumb(ctx, w, h); }
} // namespace ds::settings
