// 하는 일: ui.h 의 그림 도우미 구현 (썸네일 캐시, 파일 아이콘, 고리 그리기, 끌어다 놓기 안내).
// 부르는 곳: src/files/view.cpp, panes.cpp, main.cpp.
#include "uiparts.h"
#include "../common/uikit.h"
#include <pixman.h>
#include <time.h>
#include <cstdio>
#include <cstring>
#include <cmath>

namespace dsf {

const char *FOLDER_SVG = "/usr/share/delayos/apps/files/qml/folder.svg";

uint64_t now_ms() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return uint64_t(ts.tv_sec) * 1000 + uint64_t(ts.tv_nsec / 1000000);
}

void draw_mid(Canvas &c, const TextLayout &t, float x, float cy, Color col) {
    c.text(t, x, std::round(cy - t.height() / 2 + t.ascent()), col);
}

static size_t u8_back(const std::string &s, size_t i) {
    while (i > 0 && (uint8_t(s[i]) & 0xC0) == 0x80) i--;
    return i;
}
std::string elide_middle(const std::string &s, float size, Weight w, float max_w) {
    TextLayout t;
    t.set(s, size, w, 1);
    if (t.width() <= max_w || s.empty()) return s;
    // keep as many characters as fit, half from each end
    size_t lo = 0, hi = s.size();
    std::string best = "…";
    while (lo < hi) {
        size_t mid = (lo + hi + 1) / 2;
        size_t a = u8_back(s, mid / 2 + (mid & 1)), bstart = u8_back(s, s.size() - mid / 2);
        if (bstart < a) bstart = a;
        std::string cand = s.substr(0, a) + "…" + s.substr(bstart);
        t.set(cand, size, w, 1);
        if (t.width() <= max_w) { best = cand; lo = mid; }
        else hi = mid - 1;
    }
    return best;
}

// ---------------------------------------------------------------- ThumbCache
ThumbCache &ThumbCache::get() { static ThumbCache *c = new ThumbCache; return *c; }

void ThumbCache::put(const std::string &key, pixman_image_t *img) {
    auto &e = map_[key];
    if (e.img) pixman_image_unref(e.img);
    e.img = img;
    e.loading = false;
    order_.push_back(key);
    while (order_.size() > 600) {
        auto it = map_.find(order_.front());
        if (it != map_.end() && !it->second.loading) {
            if (it->second.img) pixman_image_unref(it->second.img);
            map_.erase(it);
        }
        order_.pop_front();
    }
}

// the picture's own size from its header (PNG, JPEG, GIF, WebP): icon::load_file scales to exactly w × h, so
// the aspect-fit size is worked out here first
static bool image_size(const std::string &path, int &w, int &h) {
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) return false;
    unsigned char b[64];
    size_t n = fread(b, 1, sizeof b, f);
    auto be16 = [](const unsigned char *p) { return (p[0] << 8) | p[1]; };
    auto be32 = [](const unsigned char *p) { return int((uint32_t(p[0]) << 24) | (p[1] << 16) | (p[2] << 8) | p[3]); };
    bool ok = false;
    if (n >= 24 && !memcmp(b, "\x89PNG", 4)) { w = be32(b + 16); h = be32(b + 20); ok = true; }
    else if (n >= 10 && !memcmp(b, "GIF8", 4)) { w = b[6] | (b[7] << 8); h = b[8] | (b[9] << 8); ok = true; }
    else if (n >= 30 && !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WEBP", 4)) {
        if (!memcmp(b + 12, "VP8X", 4)) { w = 1 + (b[24] | (b[25] << 8) | (b[26] << 16)); h = 1 + (b[27] | (b[28] << 8) | (b[29] << 16)); ok = true; }
        else if (!memcmp(b + 12, "VP8L", 4)) {
            uint32_t v = b[21] | (b[22] << 8) | (b[23] << 16) | (uint32_t(b[24]) << 24);
            w = 1 + int(v & 0x3FFF);
            h = 1 + int((v >> 14) & 0x3FFF);
            ok = true;
        } else if (!memcmp(b + 12, "VP8 ", 4)) { w = (b[26] | (b[27] << 8)) & 0x3FFF; h = (b[28] | (b[29] << 8)) & 0x3FFF; ok = true; }
    } else if (n >= 4 && b[0] == 0xFF && b[1] == 0xD8) {
        // JPEG: walk the markers to the frame header (SOFn)
        fseek(f, 2, SEEK_SET);
        unsigned char m[9];
        for (int guard = 0; guard < 512 && fread(m, 1, 4, f) == 4; guard++) {
            if (m[0] != 0xFF) break;
            int marker = m[1], len = be16(m + 2);
            if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
                if (fread(m, 1, 5, f) == 5) { h = be16(m + 1); w = be16(m + 3); ok = true; }
                break;
            }
            if (len < 2 || fseek(f, len - 2, SEEK_CUR) != 0) break;
        }
    }
    fclose(f);
    return ok && w > 0 && h > 0 && w < 100000 && h < 100000;
}

pixman_image_t *ThumbCache::file(const std::string &f, int px, uint32_t gen) {
    std::string key = f + "\x1f" + std::to_string(px) + "#" + std::to_string(gen);
    auto it = map_.find(key);
    if (it != map_.end()) return it->second.img;
    map_[key].loading = true;
    auto res = std::make_shared<pixman_image_t *>(nullptr);
    sk::work::run([f, px, res] {
        int w = px, h = px;
        if (image_size(f, w, h) && (w > px || h > px)) {      // fit inside px × px, never enlarged
            double k = std::min(double(px) / w, double(px) / h);
            w = std::max(1, int(std::lround(w * k)));
            h = std::max(1, int(std::lround(h * k)));
        }
        *res = icon::load_file(f.c_str(), w, h);
    }, [this, key, res] {
        put(key, *res);
        if (changed) changed();
    });
    return nullptr;
}

pixman_image_t *ThumbCache::image(Backend &b, const std::string &path, bool big) {
    if (!b.thumbs) return nullptr;
    auto t = b.thumbs->url(path, big);
    if (t.file.empty()) return nullptr;
    return file(t.file, big ? 256 : 128, t.gen);
}

// ---------------------------------------------------------------- FileIcon
void draw_file_icon(Canvas &c, Backend &b, const IconSpec &s, float x, float y, float size, float alpha) {
    float sc = c.scale();
    auto put_icon = [&](const std::string &name) {
        int px = int(std::lround(size * sc));
        pixman_image_t *img = icon::get(name, px);
        if (!img && name != "application-x-executable") img = icon::get("application-x-executable", px);
        if (img) {
            int iw = pixman_image_get_width(img), ih = pixman_image_get_height(img);
            c.image(img, x + (px - iw) / 2.f / sc, y + (px - ih) / 2.f / sc, alpha);   // Canvas::image takes logical x, y
        }
    };
    if (s.isDir) {
        put_icon(FOLDER_SVG);
        if (!s.glyph.empty())
            draw_glyph(c, s.glyph, x + size / 2, y + size / 2 + size * .09f, std::round(size * .36f), Color::white(alpha), 1.8f);
        return;
    }
    if (s.isImage) {
        if (pixman_image_t *img = ThumbCache::get().image(b, s.path, size > 96)) {
            // Qt Image: implicit size = the decoded pixels, shown at most size × size·0.8, never enlarged
            float iw = float(pixman_image_get_width(img)), ih = float(pixman_image_get_height(img));
            float k = std::min(1.f, std::min(size / std::max(1.f, iw), size * .8f / std::max(1.f, ih)));
            float w = iw * k, h = ih * k;
            Rect r{std::round(x + (size - w) / 2), std::round(y + (size - h) / 2), std::round(w), std::round(h)};
            c.image_scaled(img, r, alpha);
            c.border(r, 2, 1, Color::white(.12f * alpha));
            return;
        }
    }
    put_icon(s.icon.empty() ? "application-x-executable" : s.icon);
}

// ---------------------------------------------------------------- arcs (Shape PathAngleArc), drawn as an a8 mask
void draw_arc(Canvas &c, float cx, float cy, float r, float width, float a0, float sweep, Color col, bool round_cap) {
    if (sweep <= 0.01f) return;
    float sc = c.scale();
    float R = (r + width / 2 + 1) * sc;
    int x0 = int(std::floor(cx * sc - R)), y0 = int(std::floor(cy * sc - R));
    int n = int(std::ceil(2 * R)) + 1;
    pixman_image_t *m = pixman_image_create_bits(PIXMAN_a8, n, n, nullptr, 0);
    if (!m) return;
    uint8_t *px = reinterpret_cast<uint8_t *>(pixman_image_get_data(m));
    int stride = pixman_image_get_stride(m);
    float rd = r * sc, hw = width * sc / 2;
    float s0 = a0 * float(M_PI) / 180, sw = std::min(360.f, sweep) * float(M_PI) / 180;
    float ccx = cx * sc - x0, ccy = cy * sc - y0;
    float ex0 = ccx + rd * std::cos(s0), ey0 = ccy + rd * std::sin(s0);
    float ex1 = ccx + rd * std::cos(s0 + sw), ey1 = ccy + rd * std::sin(s0 + sw);
    for (int j = 0; j < n; j++)
        for (int i = 0; i < n; i++) {
            float acc = 0;
            for (int sy = 0; sy < 3; sy++)
                for (int sx = 0; sx < 3; sx++) {
                    float px_ = i + (sx + .5f) / 3, py_ = j + (sy + .5f) / 3;
                    float dx = px_ - ccx, dy = py_ - ccy;
                    float d = std::sqrt(dx * dx + dy * dy);
                    bool in = false;
                    if (std::fabs(d - rd) <= hw) {
                        float a = std::atan2(dy, dx) - s0;
                        while (a < 0) a += 2 * float(M_PI);
                        while (a >= 2 * float(M_PI)) a -= 2 * float(M_PI);
                        in = sweep >= 360 || a <= sw;
                    }
                    if (!in && round_cap && sweep < 360) {
                        float d0 = std::hypot(px_ - ex0, py_ - ey0), d1 = std::hypot(px_ - ex1, py_ - ey1);
                        in = d0 <= hw || d1 <= hw;
                    }
                    if (in) acc += 1;
                }
            px[j * stride + i] = uint8_t(std::lround(acc / 9 * 255));
        }
    c.mask(m, x0, y0, col);
    pixman_image_unref(m);
}

} // namespace dsf
