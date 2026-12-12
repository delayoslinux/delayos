// 하는 일: 제어 센터 안의 알림 목록 (NT-30..36): "알림 / 모두 지우기" 머리, 앱별 묶음(접힘 1개, "N개 모두 표시"),
//          카드(눌러 기본 동작, × 로 닫기, 오른쪽으로 밀어 닫기), 모두 지우기 움직임.
//          제어 센터가 자리(y)와 너비를 정해 주고, 이 부품은 자기 좌표(0,0 = 목록 왼쪽 위)로 그려요.
// 부르는 곳: power/controlcenter.cpp.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "gfx/canvas.h"
#include "gfx/text.h"

namespace ds::s3 {

class NoteList {
public:
    NoteList();
    ~NoteList();
    std::function<void(const Rect &)> invalidate;   // list coordinates
    std::function<void()> relayout;                  // height changed
    float build(float scale);                        // rows from the history; returns the height (0 = hidden)
    float height() const { return h_; }
    void paint(Canvas &c, float ox, float oy, const Rect &dirty);   // dirty in surface coordinates
    void motion(float x, float y);
    void leave();
    void button(bool pressed, float x, float y);
    bool animating();                                // invalidates its own moving rows
    void reset_anim() { clearing_ = false; }

private:
    struct Row {
        enum Kind { Header, Group, Card } kind = Header;
        uint32_t id = 0;              // card: notification id
        std::string app;              // group key
        float y = 0, h = 0;
        int count = 0;                // group: children
        TextLayout a, b, c;           // header/group texts or summary/body
    };
    std::vector<Row> rows_;
    std::vector<std::string> expanded_;
    float h_ = 0, scale_ = 1;
    int hover_ = -1, press_ = -1;
    int hover_part_ = 0;              // 1 = "clear all"/"show all"/× hot spot
    // swipe (NT-34)
    int drag_ = -1;
    float drag_x0_ = 0, drag_dx_ = 0;
    bool dragging_ = false;
    struct Fly { uint32_t id; float from, to; uint64_t t0; int ms; bool dismiss; };
    std::vector<Fly> fly_;
    bool clearing_ = false;
    uint64_t clear_t0_ = 0;
    int conn_[3] = {-1, -1, -1};
    int hit(float x, float y, int &part) const;
    float offset(const Row &r, float &alpha) const;
    Rect row_rect(int i) const;
};

}
