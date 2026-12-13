// 하는 일: 캡처 도구(C++)의 화면 오버레이. 화면마다 전체 화면 레이어 하나를 띄우고(OverlayScreen.qml), 고르는 영역은
//          바탕 화면 좌표 하나로 나눠 가져요(Overlay.qml): 사각형 / 자유형 / 창 / 전체 화면 / 이 화면(화면이 둘 이상일 때).
// 부르는 곳: src/snip/main.cpp.
#pragma once
#include "backend.h"
#include "gfx/canvas.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

namespace snip {
class ScreenWin;

class Overlay {
public:
    std::string mode = "rect";                       // rect | free | window | full
    std::function<void(Img)> done;
    std::function<void()> cancelled;
    void start(Img grab);
    void set_mode(const std::string &m);
    void cancel();

    // shared by the screen windows (desktop logical coordinates, origin = desk top left)
    Img shot;
    ds::Rect desk{0, 0, 1, 1};
    float rx = 1, ry = 1;
    std::vector<Win> wins;
    int hover = -1;
    bool sel = false;
    float ax = 0, ay = 0, bx = 0, by = 0;
    std::vector<ds::Pt> points;
    bool shown = false;
    float sx() const { return std::min(ax, bx); }
    float sy() const { return std::min(ay, by); }
    float sw() const { return std::abs(bx - ax); }
    float sh() const { return std::abs(by - ay); }
    ds::Rect hole() const;
    int screens() const { return int(wins_.size()); }
    void press(bool right, float x, float y);
    void move(bool pressed, float x, float y);
    void release();
    void finish(float x, float y, float w, float h, const std::vector<ds::Pt> *poly);
    void repaint();
private:
    std::vector<ScreenWin *> wins_;
    void ensure_windows();
};
}
