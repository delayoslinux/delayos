// 하는 일: picture.h 구현. 디코더는 모두 스레드에 안전해요(공유 상태 없음): 백그라운드 스레드 2개가 돌려요.
#include "gfx/picture.h"
#include "core/loop.h"
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <csetjmp>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fcntl.h>
#include <map>
#include <mutex>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <thread>
#include <unistd.h>
#include <gif_lib.h>
#include <jpeglib.h>
#include <png.h>
#include <webp/decode.h>
#include <webp/demux.h>
#include <nanosvg/nanosvg.h>
#include <nanosvg/nanosvgrast.h>

namespace ds::picture {
namespace {
bool read_file(const std::string &path, std::string &out) {
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    char buf[65536];
    ssize_t n;
    while ((n = read(fd, buf, sizeof buf)) > 0) {
        out.append(buf, size_t(n));
        if (out.size() > (256u << 20)) break;   // not an image we want
    }
    close(fd);
    return n == 0;
}

enum class Kind { None, Png, Jpeg, Gif, Webp, Svg };
Kind sniff(const std::string &b) {
    auto u = reinterpret_cast<const unsigned char *>(b.data());
    size_t n = b.size();
    if (n >= 8 && !memcmp(u, "\x89PNG\r\n\x1a\n", 8)) return Kind::Png;
    if (n >= 3 && u[0] == 0xFF && u[1] == 0xD8 && u[2] == 0xFF) return Kind::Jpeg;
    if (n >= 6 && (!memcmp(u, "GIF87a", 6) || !memcmp(u, "GIF89a", 6))) return Kind::Gif;
    if (n >= 12 && !memcmp(u, "RIFF", 4) && !memcmp(u + 8, "WEBP", 4)) return Kind::Webp;
    size_t i = 0;
    while (i < n && i < 512 && (isspace(u[i]) || u[i] == 0xEF || u[i] == 0xBB || u[i] == 0xBF)) i++;
    if (i < n && u[i] == '<' && b.find("<svg", 0) != std::string::npos) return Kind::Svg;
    return Kind::None;
}

// the size of the result for a w x h source
void target(int sw, int sh, int mw, int mh, Fit fit, int &tw, int &th) {
    tw = sw; th = sh;
    if (sw <= 0 || sh <= 0) return;
    if (fit == Fit::Stretch) { tw = mw > 0 ? mw : sw; th = mh > 0 ? mh : sh; return; }
    if (mw <= 0 && mh <= 0) return;
    double kx = mw > 0 ? double(mw) / sw : 1e9, ky = mh > 0 ? double(mh) / sh : 1e9;
    if (fit == Fit::Cover && mw > 0 && mh > 0) { tw = mw; th = mh; return; }
    double k = std::min(kx, ky);
    tw = std::max(1, int(std::lround(sw * k)));
    th = std::max(1, int(std::lround(sh * k)));
}

pixman_image_t *new_img(int w, int h) { return pixman_image_create_bits(PIXMAN_a8r8g8b8, w, h, nullptr, 0); }

// straight RGBA bytes -> premultiplied a8r8g8b8
pixman_image_t *from_rgba(const uint8_t *rgba, int w, int h) {
    pixman_image_t *img = new_img(w, h);
    if (!img) return nullptr;
    auto *d = pixman_image_get_data(img);
    int st = pixman_image_get_stride(img) / 4;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const uint8_t *p = rgba + (size_t(y) * size_t(w) + size_t(x)) * 4;
            uint32_t a = p[3], r = p[0] * a / 255, g = p[1] * a / 255, b = p[2] * a / 255;
            d[y * st + x] = a << 24 | r << 16 | g << 8 | b;
        }
    return img;
}

// scale src (taken) to tw x th; Cover cuts the middle so the aspect stays
pixman_image_t *scale(pixman_image_t *src, int tw, int th, Fit fit) {
    if (!src) return nullptr;
    int sw = pixman_image_get_width(src), sh = pixman_image_get_height(src);
    if (sw == tw && sh == th) return src;
    double kx = double(sw) / tw, ky = double(sh) / th, ox = 0, oy = 0;
    if (fit == Fit::Cover) {
        double k = std::min(kx, ky);
        ox = (sw - tw * k) / 2; oy = (sh - th * k) / 2;
        kx = ky = k;
    }
    pixman_image_t *dst = new_img(tw, th);
    pixman_transform_t t;
    pixman_transform_init_scale(&t, pixman_double_to_fixed(kx), pixman_double_to_fixed(ky));
    pixman_transform_translate(&t, nullptr, pixman_double_to_fixed(ox), pixman_double_to_fixed(oy));
    pixman_image_set_transform(src, &t);
    if (kx > 1 || ky > 1) {   // box-filtered downscale so big pictures do not alias
        int np = 0;
        pixman_fixed_t *params = pixman_filter_create_separable_convolution(&np,
            pixman_double_to_fixed(std::max(1.0, kx)), pixman_double_to_fixed(std::max(1.0, ky)),
            PIXMAN_KERNEL_IMPULSE, PIXMAN_KERNEL_IMPULSE, PIXMAN_KERNEL_BOX, PIXMAN_KERNEL_BOX, 4, 4);
        pixman_image_set_filter(src, PIXMAN_FILTER_SEPARABLE_CONVOLUTION, params, np);
        free(params);
    } else {
        pixman_image_set_filter(src, PIXMAN_FILTER_BILINEAR, nullptr, 0);
    }
    pixman_image_set_repeat(src, PIXMAN_REPEAT_PAD);
    pixman_image_composite32(PIXMAN_OP_SRC, src, nullptr, dst, 0, 0, 0, 0, 0, 0, tw, th);
    pixman_image_unref(src);
    return dst;
}

pixman_image_t *dec_png(const std::string &b, int mw, int mh, Fit fit) {
    png_image p{};
    p.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&p, b.data(), b.size())) return nullptr;
    p.format = PNG_FORMAT_RGBA;
    std::vector<uint8_t> rgba(PNG_IMAGE_SIZE(p));
    if (!png_image_finish_read(&p, nullptr, rgba.data(), 0, nullptr)) { png_image_free(&p); return nullptr; }
    int tw, th;
    target(int(p.width), int(p.height), mw, mh, fit, tw, th);
    return scale(from_rgba(rgba.data(), int(p.width), int(p.height)), tw, th, fit);
}

struct JErr { jpeg_error_mgr pub; jmp_buf jb; };
void jerr_exit(j_common_ptr c) { longjmp(reinterpret_cast<JErr *>(c->err)->jb, 1); }
pixman_image_t *dec_jpeg(const std::string &b, int mw, int mh, Fit fit) {
    jpeg_decompress_struct ci;
    JErr je;
    ci.err = jpeg_std_error(&je.pub);
    je.pub.error_exit = jerr_exit;
    pixman_image_t *volatile img = nullptr;
    if (setjmp(je.jb)) { jpeg_destroy_decompress(&ci); if (img) pixman_image_unref(img); return nullptr; }
    jpeg_create_decompress(&ci);
    jpeg_mem_src(&ci, reinterpret_cast<const unsigned char *>(b.data()), b.size());
    jpeg_read_header(&ci, TRUE);
    int tw, th;
    target(int(ci.image_width), int(ci.image_height), mw, mh, fit, tw, th);
    // the smallest DCT scale (1/8 … 1) that still covers the target: most of the work is skipped
    ci.scale_num = 1;
    ci.scale_denom = 1;
    for (unsigned d : {8u, 4u, 2u}) {
        double k = 1.0 / d;
        bool cover = fit == Fit::Cover ? (ci.image_width * k >= tw && ci.image_height * k >= th)
                                       : (ci.image_width * k >= tw && ci.image_height * k >= th);
        if (cover) { ci.scale_denom = d; break; }
    }
    ci.out_color_space = JCS_EXT_BGRA;   // little endian a8r8g8b8; alpha is 0xFF
    jpeg_start_decompress(&ci);
    int w = int(ci.output_width), h = int(ci.output_height);
    img = new_img(w, h);
    auto *d = reinterpret_cast<uint8_t *>(pixman_image_get_data(img));
    int st = pixman_image_get_stride(img);
    while (ci.output_scanline < ci.output_height) {
        JSAMPROW row = d + size_t(ci.output_scanline) * size_t(st);
        jpeg_read_scanlines(&ci, &row, 1);
    }
    jpeg_finish_decompress(&ci);
    jpeg_destroy_decompress(&ci);
    return scale(img, tw, th, fit);
}

pixman_image_t *dec_webp(const std::string &b, int mw, int mh, Fit fit) {
    auto *data = reinterpret_cast<const uint8_t *>(b.data());
    WebPDecoderConfig cfg;
    if (!WebPInitDecoderConfig(&cfg) || WebPGetFeatures(data, b.size(), &cfg.input) != VP8_STATUS_OK) return nullptr;
    int sw = cfg.input.width, sh = cfg.input.height, tw, th;
    target(sw, sh, mw, mh, fit, tw, th);
    if (fit != Fit::Cover && tw < sw) {   // libwebp scales while decoding
        cfg.options.use_scaling = 1;
        cfg.options.scaled_width = tw;
        cfg.options.scaled_height = th;
    }
    int w = cfg.options.use_scaling ? tw : sw, h = cfg.options.use_scaling ? th : sh;
    pixman_image_t *img = new_img(w, h);
    if (!img) return nullptr;
    cfg.output.colorspace = MODE_bgrA;    // premultiplied, = a8r8g8b8 on little endian
    cfg.output.is_external_memory = 1;
    cfg.output.u.RGBA.rgba = reinterpret_cast<uint8_t *>(pixman_image_get_data(img));
    cfg.output.u.RGBA.stride = pixman_image_get_stride(img);
    cfg.output.u.RGBA.size = size_t(cfg.output.u.RGBA.stride) * size_t(h);
    if (WebPDecode(data, b.size(), &cfg) != VP8_STATUS_OK) { WebPFreeDecBuffer(&cfg.output); pixman_image_unref(img); return nullptr; }
    WebPFreeDecBuffer(&cfg.output);
    return scale(img, tw, th, fit);
}

pixman_image_t *dec_svg(const std::string &b, int mw, int mh, Fit fit) {
    std::string copy = b;   // nsvgParse writes into the text
    svg_current_color(copy);
    NSVGimage *im = nsvgParse(copy.data(), "px", 96);
    if (!im) return nullptr;
    int sw = std::max(1, int(std::ceil(im->width))), sh = std::max(1, int(std::ceil(im->height))), tw, th;
    if (mw <= 0 && mh <= 0) { mw = sw; mh = sh; }
    bool cover = fit == Fit::Cover && mw > 0 && mh > 0;
    if (cover) { tw = mw; th = mh; }      // filled and cropped in the middle
    else target(sw, sh, mw, mh, fit == Fit::Cover ? Fit::Fit : fit, tw, th);
    NSVGrasterizer *r = nsvgCreateRasterizer();   // one per call: thread safe
    std::vector<uint8_t> rgba(size_t(tw) * size_t(th) * 4);
    float kx = float(tw) / float(im->width > 0 ? im->width : 1), ky = float(th) / float(im->height > 0 ? im->height : 1);
    float k = cover ? std::max(kx, ky) : std::min(kx, ky);
    nsvgRasterize(r, im, (tw - im->width * k) / 2, (th - im->height * k) / 2, k, rgba.data(), tw, th, tw * 4);
    nsvgDeleteRasterizer(r);
    nsvgDelete(im);
    return from_rgba(rgba.data(), tw, th);
}

// ---- GIF: every frame composed on a canvas (disposal 2 = background, 3 = previous)
struct GifMem { const std::string *b; size_t off; };
int gif_read(GifFileType *g, GifByteType *out, int n) {
    auto *m = static_cast<GifMem *>(g->UserData);
    size_t k = std::min(size_t(n), m->b->size() - m->off);
    memcpy(out, m->b->data() + m->off, k);
    m->off += k;
    return int(k);
}
AnimPtr dec_gif(const std::string &b, int mw, int mh, Fit fit, bool first_only) {
    GifMem m{&b, 0};
    int err = 0;
    GifFileType *g = DGifOpen(&m, gif_read, &err);
    if (!g) return nullptr;
    if (DGifSlurp(g) != GIF_OK || g->ImageCount < 1 || g->SWidth <= 0 || g->SHeight <= 0) { DGifCloseFile(g, &err); return nullptr; }
    int W = g->SWidth, H = g->SHeight, tw, th;
    target(W, H, mw, mh, fit, tw, th);
    std::vector<uint8_t> canvas(size_t(W) * size_t(H) * 4, 0), prev;
    auto anim = std::make_shared<Animation>();
    for (int i = 0; i < g->ImageCount; i++) {
        SavedImage &si = g->SavedImages[i];
        GraphicsControlBlock gcb{};
        gcb.TransparentColor = NO_TRANSPARENT_COLOR;
        DGifSavedExtensionToGCB(g, i, &gcb);
        if (gcb.DisposalMode == DISPOSE_PREVIOUS) prev = canvas;
        ColorMapObject *cm = si.ImageDesc.ColorMap ? si.ImageDesc.ColorMap : g->SColorMap;
        const GifImageDesc &d = si.ImageDesc;
        if (cm)
            for (int y = 0; y < d.Height; y++)
                for (int x = 0; x < d.Width; x++) {
                    int cx = d.Left + x, cy = d.Top + y;
                    if (cx < 0 || cy < 0 || cx >= W || cy >= H) continue;
                    int idx = si.RasterBits[y * d.Width + x];
                    if (idx == gcb.TransparentColor || idx >= cm->ColorCount) continue;
                    uint8_t *p = &canvas[(size_t(cy) * size_t(W) + size_t(cx)) * 4];
                    p[0] = cm->Colors[idx].Red; p[1] = cm->Colors[idx].Green; p[2] = cm->Colors[idx].Blue; p[3] = 255;
                }
        anim->frames.push_back(std::make_shared<Image>(scale(from_rgba(canvas.data(), W, H), tw, th, fit)));
        anim->delay_ms.push_back(std::max(20, gcb.DelayTime * 10));
        if (first_only) break;
        if (gcb.DisposalMode == DISPOSE_BACKGROUND)
            for (int y = d.Top; y < d.Top + d.Height && y < H; y++)
                for (int x = d.Left; x < d.Left + d.Width && x < W; x++)
                    if (x >= 0 && y >= 0) memset(&canvas[(size_t(y) * size_t(W) + size_t(x)) * 4], 0, 4);
        if (gcb.DisposalMode == DISPOSE_PREVIOUS && !prev.empty()) canvas = prev;
    }
    for (int i = 0; i < g->ExtensionBlockCount; i++) {   // NETSCAPE2.0 loop count
        ExtensionBlock &e = g->ExtensionBlocks[i];
        if (e.Function == APPLICATION_EXT_FUNC_CODE && e.ByteCount >= 11 && !memcmp(e.Bytes, "NETSCAPE2.0", 11) && i + 1 < g->ExtensionBlockCount) {
            ExtensionBlock &n = g->ExtensionBlocks[i + 1];
            if (n.ByteCount >= 3) anim->loops = n.Bytes[1] | n.Bytes[2] << 8;
        }
    }
    DGifCloseFile(g, &err);
    return anim;
}

AnimPtr dec_webp_anim(const std::string &b, int mw, int mh, Fit fit, bool first_only = false) {
    WebPData wd{reinterpret_cast<const uint8_t *>(b.data()), b.size()};
    WebPAnimDecoderOptions o;
    if (!WebPAnimDecoderOptionsInit(&o)) return nullptr;
    o.color_mode = MODE_bgrA;
    o.use_threads = 0;
    WebPAnimDecoder *dec = WebPAnimDecoderNew(&wd, &o);
    if (!dec) return nullptr;
    WebPAnimInfo info;
    WebPAnimDecoderGetInfo(dec, &info);
    int W = int(info.canvas_width), H = int(info.canvas_height), tw, th;
    target(W, H, mw, mh, fit, tw, th);
    auto anim = std::make_shared<Animation>();
    anim->loops = int(info.loop_count);
    int last_ts = 0;
    while (WebPAnimDecoderHasMoreFrames(dec)) {
        uint8_t *buf;
        int ts;
        if (!WebPAnimDecoderGetNext(dec, &buf, &ts)) break;
        pixman_image_t *img = new_img(W, H);
        auto *d = reinterpret_cast<uint8_t *>(pixman_image_get_data(img));
        int st = pixman_image_get_stride(img);
        for (int y = 0; y < H; y++) memcpy(d + size_t(y) * size_t(st), buf + size_t(y) * size_t(W) * 4, size_t(W) * 4);
        anim->frames.push_back(std::make_shared<Image>(scale(img, tw, th, fit)));
        anim->delay_ms.push_back(std::max(20, ts - last_ts));
        last_ts = ts;
        if (first_only) break;
    }
    WebPAnimDecoderDelete(dec);
    if (anim->frames.empty()) return nullptr;
    return anim;
}

pixman_image_t *decode(const std::string &b, int mw, int mh, Fit fit) {
    switch (sniff(b)) {
    case Kind::Png: return dec_png(b, mw, mh, fit);
    case Kind::Jpeg: return dec_jpeg(b, mw, mh, fit);
    case Kind::Webp: {
        if (pixman_image_t *i = dec_webp(b, mw, mh, fit)) return i;
        AnimPtr a = dec_webp_anim(b, mw, mh, fit, true);   // an animated WebP: its first frame
        if (!a || a->frames.empty()) return nullptr;
        pixman_image_t *i = a->frames[0]->img;
        pixman_image_ref(i);
        return i;
    }
    case Kind::Svg: return dec_svg(b, mw, mh, fit);
    case Kind::Gif: {
        AnimPtr a = dec_gif(b, mw, mh, fit, true);
        if (!a || a->frames.empty()) return nullptr;
        pixman_image_t *i = a->frames[0]->img;
        pixman_image_ref(i);
        return i;
    }
    default: return nullptr;
    }
}

// ---- background decodes: 2 threads, results handed to the loop through an eventfd
struct Pool {
    std::mutex mu;
    std::condition_variable cv;
    std::deque<std::function<std::function<void()>()>> jobs;   // job returns what to run on the loop
    std::vector<std::function<void()>> done;
    int efd = -1;
    bool started = false;
    void start() {
        if (started) return;
        started = true;
        efd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
        Loop::get().watch(efd, EPOLLIN, [this](uint32_t) {
            uint64_t v;
            while (read(efd, &v, sizeof v) > 0) {}
            std::vector<std::function<void()>> d;
            { std::lock_guard<std::mutex> l(mu); d.swap(done); }
            for (auto &f : d) f();
        });
        for (int i = 0; i < 2; i++)
            std::thread([this] {
                for (;;) {
                    std::function<std::function<void()>()> j;
                    {
                        std::unique_lock<std::mutex> l(mu);
                        cv.wait(l, [this] { return !jobs.empty(); });
                        j = std::move(jobs.front());
                        jobs.pop_front();
                    }
                    auto r = j();
                    { std::lock_guard<std::mutex> l(mu); done.push_back(std::move(r)); }
                    uint64_t one = 1;
                    (void)!write(efd, &one, sizeof one);
                }
            }).detach();
    }
    void add(std::function<std::function<void()>()> j) {
        start();
        { std::lock_guard<std::mutex> l(mu); jobs.push_back(std::move(j)); }
        cv.notify_one();
    }
};
Pool &pool() { static Pool *p = new Pool; return *p; }   // never destroyed: the threads live with the app

struct Entry { Ptr img; bool pending = true, used = true; std::vector<std::function<void()>> ready; };
std::map<std::string, Entry> g_cache;
} // namespace

int Animation::frame_at(uint64_t ms) const {
    if (frames.size() < 2) return 0;
    uint64_t total = 0;
    for (int d : delay_ms) total += uint64_t(d);
    if (!total) return 0;
    if (loops > 0 && ms >= total * uint64_t(loops)) return int(frames.size()) - 1;
    uint64_t t = ms % total;
    for (size_t i = 0; i < delay_ms.size(); i++) {
        if (t < uint64_t(delay_ms[i])) return int(i);
        t -= uint64_t(delay_ms[i]);
    }
    return int(frames.size()) - 1;
}

Ptr load_memory(const std::string &bytes, int mw, int mh, Fit fit) {
    pixman_image_t *i = decode(bytes, mw, mh, fit);
    return i ? std::make_shared<Image>(i) : nullptr;
}
Ptr load(const std::string &path, int mw, int mh, Fit fit) {
    std::string b;
    if (!read_file(path, b)) return nullptr;
    return load_memory(b, mw, mh, fit);
}
AnimPtr load_animation(const std::string &path, int mw, int mh, Fit fit) {
    std::string b;
    if (!read_file(path, b)) return nullptr;
    Kind k = sniff(b);
    if (k == Kind::Gif) return dec_gif(b, mw, mh, fit, false);
    if (k == Kind::Webp) {
        WebPBitstreamFeatures f;
        if (WebPGetFeatures(reinterpret_cast<const uint8_t *>(b.data()), b.size(), &f) == VP8_STATUS_OK && f.has_animation)
            return dec_webp_anim(b, mw, mh, fit);
    }
    Ptr p = load_memory(b, mw, mh, fit);
    if (!p) return nullptr;
    auto a = std::make_shared<Animation>();
    a->frames.push_back(p);
    a->delay_ms.push_back(1000);
    return a;
}
bool size_of(const std::string &path, int &w, int &h) {
    // enough of the file for every header we read (JPEG SOF can be far in: read up to 256 KB)
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    std::string b(262144, '\0');
    ssize_t n = read(fd, b.data(), b.size());
    close(fd);
    if (n <= 0) return false;
    b.resize(size_t(n));
    auto u = reinterpret_cast<const unsigned char *>(b.data());
    switch (sniff(b)) {
    case Kind::Png:
        if (b.size() < 24) return false;
        w = int(u[16] << 24 | u[17] << 16 | u[18] << 8 | u[19]); h = int(u[20] << 24 | u[21] << 16 | u[22] << 8 | u[23]);
        return true;
    case Kind::Gif: w = u[6] | u[7] << 8; h = u[8] | u[9] << 8; return true;
    case Kind::Webp: return WebPGetInfo(u, b.size(), &w, &h) != 0;
    case Kind::Jpeg:
        for (size_t i = 2; i + 9 < b.size();) {
            if (u[i] != 0xFF) { i++; continue; }
            unsigned mk = u[i + 1];
            if (mk >= 0xC0 && mk <= 0xCF && mk != 0xC4 && mk != 0xC8 && mk != 0xCC) {
                h = u[i + 5] << 8 | u[i + 6]; w = u[i + 7] << 8 | u[i + 8];
                return true;
            }
            i += 2 + size_t(u[i + 2] << 8 | u[i + 3]);
        }
        return false;
    default: {
        Ptr p = load_memory(b, 0, 0, Fit::Fit);
        if (!p) return false;
        w = p->w(); h = p->h();
        return true;
    }
    }
}

void load_async(const std::string &path, int mw, int mh, Fit fit, std::function<void(Ptr)> done) {
    pool().add([path, mw, mh, fit, done]() -> std::function<void()> {
        Ptr p = load(path, mw, mh, fit);
        return [p, done] { if (done) done(p); };
    });
}
void load_animation_async(const std::string &path, int mw, int mh, Fit fit, std::function<void(AnimPtr)> done) {
    pool().add([path, mw, mh, fit, done]() -> std::function<void()> {
        AnimPtr p = load_animation(path, mw, mh, fit);
        return [p, done] { if (done) done(p); };
    });
}

Ptr cached(const std::string &path, int w, int h, Fit fit, std::function<void()> ready) {
    std::string key = path + '\x1f' + std::to_string(w) + 'x' + std::to_string(h) + '/' + std::to_string(int(fit));
    auto it = g_cache.find(key);
    if (it != g_cache.end()) {
        it->second.used = true;
        if (!it->second.pending) return it->second.img;
        if (ready) it->second.ready.push_back(std::move(ready));
        return nullptr;
    }
    Entry &e = g_cache[key];
    if (ready) e.ready.push_back(std::move(ready));
    load_async(path, w, h, fit, [key](Ptr p) {
        auto f = g_cache.find(key);
        if (f == g_cache.end()) return;   // trimmed meanwhile
        f->second.img = p;
        f->second.pending = false;
        auto r = std::move(f->second.ready);
        for (auto &cb : r) cb();
    });
    return nullptr;
}
void trim() {
    for (auto it = g_cache.begin(); it != g_cache.end();) {
        if (!it->second.used && !it->second.pending) it = g_cache.erase(it);
        else { it->second.used = false; ++it; }
    }
}
} // namespace ds::picture
