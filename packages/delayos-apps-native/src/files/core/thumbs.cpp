// 하는 일: thumbs.h 의 구현이에요. 캐시 확인 → 직접 디코드(PNG/JPEG/WebP) 또는 Qt 도우미 → 줄이기 → PNG 저장
//          (Thumb::URI, Thumb::MTime 글자 포함, 임시 파일에 쓴 뒤 이름 바꾸기).
// 부르는 곳: 화면(S2)의 Backend (Thumbs), 시험 도구 files-core-test.
#include "thumbs.h"
#include "transfer.h"     // mono_now
#include "util.h"

#include <algorithm>
#include <cerrno>
#include <csetjmp>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <jpeglib.h>
#include <png.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>
#include <webp/decode.h>
#include <webp/demux.h>

#ifndef DSF_THUMBQ
#define DSF_THUMBQ "/usr/lib/delayos/delay-files-thumbq"
#endif

namespace dsf::core::thumbs {

namespace {
struct Img { int w = 0, h = 0; std::vector<uint8_t> px; bool alpha = false; int full_w = 0, full_h = 0; };   // RGBA, straight alpha (full_*: the file's own size when the decoder shrank it)

// ---------------------------------------------------------------- decoders
bool read_all(const std::string &path, std::string &out) { return read_file(path, out, 512u << 20); }

bool decode_png(const std::string &data, Img &img) {
    png_image im;
    memset(&im, 0, sizeof im);
    im.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&im, data.data(), data.size())) return false;
    im.format = PNG_FORMAT_RGBA;
    img.w = (int)im.width; img.h = (int)im.height;
    img.px.resize((size_t)img.w * img.h * 4);
    if (!png_image_finish_read(&im, nullptr, img.px.data(), 0, nullptr)) { png_image_free(&im); return false; }
    img.alpha = true;
    return true;
}

struct JErr { jpeg_error_mgr pub; jmp_buf jb; };
void jerr_exit(j_common_ptr c) { longjmp(reinterpret_cast<JErr *>(c->err)->jb, 1); }

int exif_orientation(jpeg_decompress_struct &ci) {
    for (jpeg_saved_marker_ptr m = ci.marker_list; m; m = m->next) {
        if (m->marker != JPEG_APP0 + 1 || m->data_length < 14 || memcmp(m->data, "Exif\0\0", 6)) continue;
        const uint8_t *t = m->data + 6;
        size_t n = m->data_length - 6;
        bool le = t[0] == 'I';
        auto u16 = [&](size_t o) -> unsigned { return o + 2 > n ? 0 : le ? t[o] | t[o + 1] << 8 : t[o] << 8 | t[o + 1]; };
        auto u32 = [&](size_t o) -> size_t { return o + 4 > n ? 0 : le ? (size_t)t[o] | t[o + 1] << 8 | t[o + 2] << 16 | (size_t)t[o + 3] << 24
                                                                    : (size_t)t[o] << 24 | t[o + 1] << 16 | t[o + 2] << 8 | t[o + 3]; };
        size_t ifd = u32(4);
        unsigned count = u16(ifd);
        for (unsigned i = 0; i < count; i++) {
            size_t e = ifd + 2 + i * 12;
            if (u16(e) == 0x0112) { unsigned v = u16(e + 8); return v >= 1 && v <= 8 ? (int)v : 1; }
        }
    }
    return 1;
}

bool decode_jpeg(const std::string &data, int px, Img &img, int &orient) {
    jpeg_decompress_struct ci;
    JErr err;
    ci.err = jpeg_std_error(&err.pub);
    err.pub.error_exit = jerr_exit;
    if (setjmp(err.jb)) { jpeg_destroy_decompress(&ci); return false; }
    jpeg_create_decompress(&ci);
    jpeg_mem_src(&ci, reinterpret_cast<const unsigned char *>(data.data()), data.size());
    jpeg_save_markers(&ci, JPEG_APP0 + 1, 0xffff);
    jpeg_read_header(&ci, TRUE);
    orient = exif_orientation(ci);
    // the smallest DCT scale that still covers px (libjpeg does the first part of the shrinking)
    ci.scale_num = 1;
    ci.scale_denom = 1;
    for (int d : {8, 4, 2}) {
        if ((int)(ci.image_width / d) >= px && (int)(ci.image_height / d) >= px) { ci.scale_denom = d; break; }
    }
    bool cmyk = ci.jpeg_color_space == JCS_CMYK || ci.jpeg_color_space == JCS_YCCK;
    ci.out_color_space = cmyk ? JCS_CMYK : JCS_EXT_RGBA;
    jpeg_start_decompress(&ci);
    img.w = (int)ci.output_width; img.h = (int)ci.output_height;
    img.full_w = (int)ci.image_width; img.full_h = (int)ci.image_height;
    img.px.resize((size_t)img.w * img.h * 4);
    while (ci.output_scanline < ci.output_height) {
        uint8_t *row = img.px.data() + (size_t)ci.output_scanline * img.w * 4;
        jpeg_read_scanlines(&ci, &row, 1);
    }
    if (cmyk) {
        bool inv = ci.saw_Adobe_marker;
        for (size_t i = 0; i < img.px.size(); i += 4) {
            int c = img.px[i], m = img.px[i + 1], y = img.px[i + 2], k = img.px[i + 3];
            if (inv) { c = 255 - c; m = 255 - m; y = 255 - y; k = 255 - k; }
            img.px[i] = (uint8_t)((255 - c) * (255 - k) / 255);
            img.px[i + 1] = (uint8_t)((255 - m) * (255 - k) / 255);
            img.px[i + 2] = (uint8_t)((255 - y) * (255 - k) / 255);
            img.px[i + 3] = 255;
        }
    }
    jpeg_finish_decompress(&ci);
    jpeg_destroy_decompress(&ci);
    img.alpha = false;
    return true;
}

bool decode_webp(const std::string &data, Img &img) {
    WebPBitstreamFeatures f;
    if (WebPGetFeatures(reinterpret_cast<const uint8_t *>(data.data()), data.size(), &f) != VP8_STATUS_OK) return false;
    if (f.has_animation) {
        WebPData wd{reinterpret_cast<const uint8_t *>(data.data()), data.size()};
        WebPAnimDecoderOptions o;
        WebPAnimDecoderOptionsInit(&o);
        o.color_mode = MODE_RGBA;
        WebPAnimDecoder *dec = WebPAnimDecoderNew(&wd, &o);
        if (!dec) return false;
        WebPAnimInfo info;
        uint8_t *buf = nullptr;
        int ts = 0;
        bool ok = WebPAnimDecoderGetInfo(dec, &info) && WebPAnimDecoderGetNext(dec, &buf, &ts) && buf;
        if (ok) {
            img.w = (int)info.canvas_width; img.h = (int)info.canvas_height;
            img.px.assign(buf, buf + (size_t)img.w * img.h * 4);
        }
        WebPAnimDecoderDelete(dec);
        img.alpha = true;
        return ok;
    }
    int w = 0, h = 0;
    uint8_t *p = WebPDecodeRGBA(reinterpret_cast<const uint8_t *>(data.data()), data.size(), &w, &h);
    if (!p) return false;
    img.w = w; img.h = h;
    img.px.assign(p, p + (size_t)w * h * 4);
    WebPFree(p);
    img.alpha = f.has_alpha;
    return true;
}

// ---------------------------------------------------------------- transforms
void orient_img(Img &img, int o) {
    if (o <= 1) return;
    int w = img.w, h = img.h;
    bool swap = o >= 5;
    int nw = swap ? h : w, nh = swap ? w : h;
    std::vector<uint8_t> out((size_t)nw * nh * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int dx, dy;
            switch (o) {
            case 2: dx = w - 1 - x; dy = y; break;
            case 3: dx = w - 1 - x; dy = h - 1 - y; break;
            case 4: dx = x; dy = h - 1 - y; break;
            case 5: dx = y; dy = x; break;
            case 6: dx = h - 1 - y; dy = x; break;
            case 7: dx = h - 1 - y; dy = w - 1 - x; break;
            default: dx = y; dy = w - 1 - x; break;   // 8
            }
            memcpy(&out[((size_t)dy * nw + dx) * 4], &img.px[((size_t)y * w + x) * 4], 4);
        }
    img.w = nw; img.h = nh; img.px.swap(out);
}

// QSize::scale(px, px, KeepAspectRatio)
void fit(int w, int h, int px, int &nw, int &nh) {
    long long rw = (long long)px * w / h;
    if (rw <= px) { nw = (int)rw; nh = px; }
    else { nw = px; nh = (int)((long long)px * h / w); }
    if (nw < 1) nw = 1;
    if (nh < 1) nh = 1;
}

// area-average shrink, premultiplied while averaging (no dark fringes at transparent edges)
void shrink(Img &img, int nw, int nh) {
    std::vector<uint8_t> out((size_t)nw * nh * 4);
    for (int oy = 0; oy < nh; oy++) {
        int y0 = (int)((long long)oy * img.h / nh), y1 = std::max(y0 + 1, (int)((long long)(oy + 1) * img.h / nh));
        for (int ox = 0; ox < nw; ox++) {
            int x0 = (int)((long long)ox * img.w / nw), x1 = std::max(x0 + 1, (int)((long long)(ox + 1) * img.w / nw));
            uint64_t r = 0, g = 0, b = 0, a = 0, n = 0;
            for (int y = y0; y < y1; y++) {
                const uint8_t *p = &img.px[((size_t)y * img.w + x0) * 4];
                for (int x = x0; x < x1; x++, p += 4) {
                    r += p[0] * p[3]; g += p[1] * p[3]; b += p[2] * p[3]; a += p[3]; n++;
                }
            }
            uint8_t *q = &out[((size_t)oy * nw + ox) * 4];
            if (a) { q[0] = (uint8_t)(r / a); q[1] = (uint8_t)(g / a); q[2] = (uint8_t)(b / a); }
            else q[0] = q[1] = q[2] = 0;
            q[3] = (uint8_t)(a / n);
        }
    }
    img.w = nw; img.h = nh; img.px.swap(out);
}

// ---------------------------------------------------------------- PNG out / in
bool write_png(const std::string &file, const Img &img, const std::string &uri, const std::string &mtime) {
    int fd = open(file.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    FILE *const f = fdopen(fd, "wb");          // const: setjmp below must not see it change
    if (!f) { close(fd); return false; }
    png_structp p = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop info = p ? png_create_info_struct(p) : nullptr;
    if (!p || !info || setjmp(png_jmpbuf(p))) { png_destroy_write_struct(&p, &info); fclose(f); unlink(file.c_str()); return false; }
    png_init_io(p, f);
    bool opaque = true;
    for (size_t i = 3; i < img.px.size() && opaque; i += 4) opaque = img.px[i] == 255;
    png_set_IHDR(p, info, img.w, img.h, 8, opaque ? PNG_COLOR_TYPE_RGB : PNG_COLOR_TYPE_RGBA, PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_text t[2];
    memset(t, 0, sizeof t);
    t[0].compression = t[1].compression = PNG_TEXT_COMPRESSION_NONE;
    t[0].key = const_cast<char *>("Thumb::URI"); t[0].text = const_cast<char *>(uri.c_str());
    t[1].key = const_cast<char *>("Thumb::MTime"); t[1].text = const_cast<char *>(mtime.c_str());
    png_set_text(p, info, t, 2);
    png_write_info(p, info);
    if (opaque) png_set_filler(p, 0, PNG_FILLER_AFTER), png_set_strip_alpha(p);
    std::vector<png_bytep> rows(img.h);
    for (int y = 0; y < img.h; y++) rows[y] = const_cast<png_bytep>(&img.px[(size_t)y * img.w * 4]);
    png_write_image(p, rows.data());
    png_write_end(p, nullptr);
    png_destroy_write_struct(&p, &info);
    return fclose(f) == 0;
}

// Thumb::MTime of a cached thumbnail ("" when unreadable or missing)
bool cached_mtime(const std::string &file, std::string &mtime) {
    FILE *f = fopen(file.c_str(), "rbe");
    if (!f) return false;
    png_structp p = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop info = p ? png_create_info_struct(p) : nullptr;
    if (!p || !info || setjmp(png_jmpbuf(p))) { png_destroy_read_struct(&p, &info, nullptr); fclose(f); return false; }
    png_init_io(p, f);
    png_read_info(p, info);
    png_textp text = nullptr;
    int n = 0;
    png_get_text(p, info, &text, &n);
    for (int i = 0; i < n; i++) if (!strcmp(text[i].key, "Thumb::MTime")) mtime = text[i].text;
    bool ok = png_get_image_width(p, info) > 0;
    png_destroy_read_struct(&p, &info, nullptr);
    fclose(f);
    return ok;
}

// ---------------------------------------------------------------- the Qt helper (other formats)
std::mutex g_helper_mu;
int g_helper_fd = -1;
pid_t g_helper_pid = -1;

void helper_close() {
    if (g_helper_fd >= 0) close(g_helper_fd);
    g_helper_fd = -1;
    if (g_helper_pid > 0) { int st; waitpid(g_helper_pid, &st, WNOHANG); }
    g_helper_pid = -1;
}
bool helper_start() {
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) < 0) return false;
    std::string bin = env("DELAY_FILES_THUMBQ", DSF_THUMBQ);
    pid_t pid = fork();
    if (pid == 0) {
        dup2(sv[1], 0); dup2(sv[1], 1);
        int nul = open("/dev/null", O_WRONLY); dup2(nul, 2);
        execl(bin.c_str(), bin.c_str(), (char *)nullptr);
        _exit(127);
    }
    close(sv[1]);
    if (pid < 0) { close(sv[0]); return false; }
    g_helper_fd = sv[0];
    g_helper_pid = pid;
    return true;
}
// "ok" (written to tmp), "nocache" (readable, not written), "fail"
std::string helper_make(const std::string &src, int px, const std::string &tmp, const std::string &uri, const std::string &mtime) {
    std::lock_guard<std::mutex> g(g_helper_mu);
    std::string req = src + '\t' + std::to_string(px) + '\t' + tmp + '\t' + uri + '\t' + mtime + '\n';
    for (int attempt = 0; attempt < 2; attempt++) {
        if (g_helper_fd < 0 && !helper_start()) return "fail";
        bool sent = send(g_helper_fd, req.data(), req.size(), MSG_NOSIGNAL) == (ssize_t)req.size();
        std::string line;
        while (sent) {
            struct pollfd pf{g_helper_fd, POLLIN, 0};
            if (poll(&pf, 1, 30000) <= 0) { sent = false; break; }      // stuck decoder: restart it
            char c;
            ssize_t n = recv(g_helper_fd, &c, 1, 0);
            if (n <= 0) { sent = false; break; }
            if (c == '\n') return line;
            line += c;
        }
        if (g_helper_pid > 0) kill(g_helper_pid, SIGKILL);
        helper_close();
    }
    return "fail";
}

enum class Kind { Png, Jpeg, Webp, Other };
Kind sniff(const std::string &d) {
    if (d.size() >= 8 && !memcmp(d.data(), "\x89PNG\r\n\x1a\n", 8)) return Kind::Png;
    if (d.size() >= 3 && !memcmp(d.data(), "\xff\xd8\xff", 3)) return Kind::Jpeg;
    if (d.size() >= 12 && !memcmp(d.data(), "RIFF", 4) && !memcmp(d.data() + 8, "WEBP", 4)) return Kind::Webp;
    return Kind::Other;
}
} // namespace

std::string cache_dir() { return xdg("XDG_CACHE_HOME", ".cache") + "/thumbnails"; }
std::string cache_path(const std::string &path, bool big) {
    return cache_dir() + (big ? "/large/" : "/normal/") + md5_hex(file_uri(path)) + ".png";
}

std::string make(const std::string &path, bool big) {
    int px = big ? 256 : 128;
    std::string uri = file_uri(path), tp = cache_path(path, big);
    struct stat st;
    if (stat(path.c_str(), &st) != 0) return "";
    std::string mtime = std::to_string((long long)st.st_mtime);
    if (starts(path, cache_dir())) return path;
    std::string have;
    if (exists(tp) && cached_mtime(tp, have) && have == mtime) return tp;
    std::string tmp = tp + "." + std::to_string((unsigned long long)std::hash<std::thread::id>{}(std::this_thread::get_id()) % 1000000007ull) + ".tmp";
    bool dir_ok = makedirs(dirname(tp), 0700);
    std::string head;
    {
        int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) return "";
        head.resize(16);
        ssize_t n = read(fd, head.data(), head.size());
        close(fd);
        head.resize(n > 0 ? n : 0);
    }
    Kind k = sniff(head);
    if (k == Kind::Other || !S_ISREG(st.st_mode)) {
        std::string r = helper_make(path, px, dir_ok ? tmp : std::string(), uri, mtime);
        if (r == "ok" && rename(tmp.c_str(), tp.c_str()) == 0) return tp;
        unlink(tmp.c_str());
        return r == "fail" ? "" : path;
    }
    std::string data;
    if (!read_all(path, data)) return "";
    Img img;
    int orient = 1;
    bool ok = k == Kind::Png ? decode_png(data, img) : k == Kind::Jpeg ? decode_jpeg(data, px, img, orient) : decode_webp(data, img);
    if (!ok || img.w <= 0 || img.h <= 0) {
        // a damaged or unusual file of a known kind: Qt may still read it
        std::string r = helper_make(path, px, dir_ok ? tmp : std::string(), uri, mtime);
        if (r == "ok" && rename(tmp.c_str(), tp.c_str()) == 0) return tp;
        unlink(tmp.c_str());
        return r == "fail" ? "" : path;
    }
    data.clear();
    data.shrink_to_fit();
    // scaled before the EXIF turn, as QImageReader does with setScaledSize + autoTransform
    const int fw = img.full_w ? img.full_w : img.w, fh = img.full_h ? img.full_h : img.h;
    if (fw > px || fh > px) {
        int nw, nh;
        fit(fw, fh, px, nw, nh);        // from the size of the file, not of the DCT-shrunk picture: Qt rounds the same way
        shrink(img, nw, nh);
    }
    orient_img(img, orient);
    if (dir_ok && write_png(tmp, img, uri, mtime) && rename(tmp.c_str(), tp.c_str()) == 0) return tp;
    unlink(tmp.c_str());
    return path;                // no cache to write to: the UI scales the picture itself
}

// ---------------------------------------------------------------- the worker pool
Thumbs::Thumbs(std::function<void()> changed) : changed_(std::move(changed)) {
    unsigned n = std::thread::hardware_concurrency();
    max_threads_ = (int)std::min(4u, std::max(2u, n ? n : 2u));
    born_ = mono_now();
}
Thumbs::~Thumbs() {
    std::unique_lock<std::mutex> l(mu_);
    stop_ = true;
    cv_.notify_all();
    cv_.wait(l, [&] { return threads_ == 0; });
}
void Thumbs::started() { std::lock_guard<std::mutex> g(mu_); gate_ = true; cv_.notify_all(); }
size_t Thumbs::size() const { std::lock_guard<std::mutex> g(mu_); return ready_.size(); }

Thumb Thumbs::url(const std::string &path, bool big) {
    auto key = std::make_pair(path, big);
    std::lock_guard<std::mutex> g(mu_);
    auto it = ready_.find(key);
    const Hit *hit = it == ready_.end() ? nullptr : &it->second;
    // the cached thumbnail was deleted meanwhile (설정 › 저장소 › 정리): make it again
    if (hit && !hit->t.file.empty() && access(hit->t.file.c_str(), F_OK) != 0) hit = nullptr;
    if (hit && mono_now() - hit->checked < 10) return hit->t;
    if (!pending_.count(key)) {       // unknown, or checked more than 10 s ago (the picture may have changed)
        pending_.insert(key);
        queue_.push_back(key);
        if (threads_ < max_threads_) {
            threads_++;
            std::thread([this] { work(); }).detach();
        }
        cv_.notify_one();
    }
    return it != ready_.end() ? it->second.t : Thumb{};
}

void Thumbs::work() {
    std::unique_lock<std::mutex> l(mu_);
    // after the first frame (≤ 2 s): taking the CPU before it would make the window late
    cv_.wait_until(l, std::chrono::steady_clock::now() + std::chrono::milliseconds(std::max(0, (int)((born_ + 2 - mono_now()) * 1000))),
                   [&] { return gate_ || stop_; });
    for (;;) {
        if (stop_) break;
        if (queue_.empty()) {
            cv_.wait_for(l, std::chrono::seconds(10), [&] { return !queue_.empty() || stop_; });
            if (queue_.empty() || stop_) break;            // idle threads leave
        }
        auto key = queue_.back();                          // newest first: what was just scrolled into view
        queue_.pop_back();
        auto old = ready_.find(key);
        bool had = old != ready_.end();
        Thumb prev = had ? old->second.t : Thumb{};
        bool gone = had && !prev.file.empty() && access(prev.file.c_str(), F_OK) != 0;
        l.unlock();
        std::string p;
        p = make(key.first, key.second);
        l.lock();
        Thumb t{p, prev.gen};
        if (gone && !p.empty() && p == prev.file) t.gen = ++gen_;          // made again under the same name
        if (!ready_.count(key)) {
            if (ready_.size() >= 20000 && !order_.empty()) { ready_.erase(order_.front()); order_.pop_front(); }
            order_.push_back(key);
        }
        ready_[key] = {t, mono_now()};
        pending_.erase(key);
        bool news = !had || prev.file != t.file || prev.gen != t.gen;
        if (news && changed_) { l.unlock(); changed_(); l.lock(); }
    }
    threads_--;
    cv_.notify_all();
}

} // namespace dsf::core::thumbs
