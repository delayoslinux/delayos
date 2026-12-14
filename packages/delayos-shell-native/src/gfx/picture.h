// 하는 일: 그림 파일 읽기 (PNG, JPEG, WebP, GIF, SVG), 움직이는 GIF/WebP, 백그라운드 디코드, 크기별 캐시.
// 부르는 곳: libdelayui 앱 (Store 표지, DelayStrap 배경, Snip).
//
// Images are premultiplied a8r8g8b8 pixman images in device pixels; draw them with Canvas::image / image_scaled.
// Fit: the image is scaled to fit inside max_w x max_h keeping its aspect (0 = no limit on that side);
// Cover: it fills the box and is cut in the middle. JPEG and WebP decode at a reduced size when they can.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <pixman.h>

namespace ds::picture {

// nanosvg has no currentColor (KDE symbolic icons: class ColorScheme-Text): put in the colour the file's own
// .ColorScheme-Text style gives, else the DelayOS text colour (UI-test 30: grey blobs). Header-only (0.3 ABI).
inline void svg_current_color(std::string &s) {
    if (s.find("currentColor") == std::string::npos) return;
    std::string col = "#e8eaee";
    if (size_t p = s.find("ColorScheme-Text"); p != std::string::npos) {
        size_t c = s.find("color:", p);
        if (c != std::string::npos && c < p + 200) {
            c += 6;
            while (c < s.size() && s[c] == ' ') c++;
            size_t e = s.find_first_of(";} \n\"'", c);
            if (e != std::string::npos && e > c && e - c <= 9 && s[c] == '#') col = s.substr(c, e - c);
        }
    }
    for (size_t p = 0; (p = s.find("currentColor", p)) != std::string::npos; p += col.size()) s.replace(p, 12, col);
}
enum class Fit { Fit, Cover, Stretch };
struct Image {                      // owns the pixman image
    pixman_image_t *img = nullptr;
    Image() = default;
    explicit Image(pixman_image_t *i) : img(i) {}
    ~Image() { if (img) pixman_image_unref(img); }
    Image(const Image &) = delete;
    Image &operator=(const Image &) = delete;
    int w() const { return img ? pixman_image_get_width(img) : 0; }
    int h() const { return img ? pixman_image_get_height(img) : 0; }
};
using Ptr = std::shared_ptr<Image>;

struct Animation {                  // GIF / animated WebP (a still image has one frame)
    std::vector<Ptr> frames;        // full frames, already composed
    std::vector<int> delay_ms;      // per frame (at least 20)
    int loops = 0;                  // 0 = for ever
    int frame_at(uint64_t ms) const;  // the frame to show `ms` after the start
};
using AnimPtr = std::shared_ptr<Animation>;

// on the calling thread (any thread)
Ptr load(const std::string &path, int max_w = 0, int max_h = 0, Fit fit = Fit::Fit);
Ptr load_memory(const std::string &bytes, int max_w = 0, int max_h = 0, Fit fit = Fit::Fit);   // a download
AnimPtr load_animation(const std::string &path, int max_w = 0, int max_h = 0, Fit fit = Fit::Fit);
bool size_of(const std::string &path, int &w, int &h);   // header only

// in a background thread; done runs on the loop (nullptr when it cannot be read). Up to 2 decodes at once.
void load_async(const std::string &path, int max_w, int max_h, Fit fit, std::function<void(Ptr)> done);
void load_animation_async(const std::string &path, int max_w, int max_h, Fit fit, std::function<void(AnimPtr)> done);

// a cache of decoded sizes (store covers): the same (path, size, fit) is decoded once; nullptr = not ready yet,
// `ready` runs when it is (once, on the loop). trim() drops what was not asked for since the last trim.
Ptr cached(const std::string &path, int w, int h, Fit fit, std::function<void()> ready = {});
void trim();
}
