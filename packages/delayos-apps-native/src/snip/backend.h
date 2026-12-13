// 하는 일: 캡처 도구(C++) 뒷단: 화면 찍기(spectacle), 자르기(자유형 마스크), 잉크 합치기, PNG/JPEG 저장, 클립보드,
//          스크린샷 폴더 경로, KWin 창 목록, KActivities 기록 지우기. 파이썬 snip/main.py 의 Backend 와 같은 일을 해요.
// 부르는 곳: src/snip/main.cpp (편집 창), src/snip/overlay.cpp (오버레이).
#pragma once
#include "gfx/canvas.h"
#include "gfx/picture.h"
#include <functional>
#include <string>
#include <vector>

namespace snip {
using Img = ds::picture::Ptr;

struct Stroke {
    std::string tool;               // pen | highlighter
    ds::Color color;
    float width = 4;
    std::vector<ds::Pt> pts;        // image px
};

// spectacle -b -n -f -o $XDG_RUNTIME_DIR/delay-snip-full-<n>.png, decoded off the loop thread.
// done(img, "") or done(nullptr, message) on the loop.
void grab(int delay_ms, std::function<void(Img, std::string)> done);
// a crop of img (device px), polygon in device px (> 2 points: outside it transparent); nullptr when empty
Img crop(const Img &src, float x, float y, float w, float h, const std::vector<ds::Pt> &poly);
// the picture with the ink (highlighter: alpha 0.4, multiply, square cap), then the crop [x y w h] (w = 0: none)
Img compose(const Img &src, const std::vector<Stroke> &strokes, const float crop[4]);
// PNG bytes (zlib level 0..9) / JPEG file
std::string png(const Img &img, int level);
bool save_jpeg(const Img &img, const std::string &path, int quality = 75);
bool save_file(const Img &img, const std::string &path, int png_level = 6);   // by extension (.jpg/.jpeg = JPEG)
// the picture on the clipboard (image/png)
void to_clipboard(const std::string &png_bytes);
// 사진 › 스크린샷 / Pictures › Screenshots (as delay-screenshot-full), a free name; "" when it cannot be made
std::string auto_path();
std::string pictures_dir();
std::string folder_label();
// the KWin window list (logical px, topmost first); done on the loop
struct Win { float x, y, w, h; std::string caption; };
void windows(std::function<void(std::vector<Win>)> done);
// spectacle reports its file to KActivities: remove our grabs from the recent documents
void forget_temps();
void on_quit();
}
