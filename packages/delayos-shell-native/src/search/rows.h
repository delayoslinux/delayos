// 하는 일: 검색 결과 줄 목록 (예전 ResultRow.qml × N). 줄은 고정 칸이라 내용만 그 자리에서 바뀌고(45% → 100%, 5 px 위로),
//          새로 차는 칸은 위에서부터 18 ms 씩 늦게 들어와요. 선택 막대는 한 개가 줄 사이를 미끄러져요.
//          바뀐 줄의 사각형만 다시 그려요.
// 부르는 곳: start/start.cpp (56 px 줄), search/commandbar.cpp (52 px 줄).
#pragma once
#include <functional>
#include <vector>
#include "search/engine.h"
#include "search/kit.h"

namespace ds {

class ResultList {
public:
    struct Style { float row_h = 56, pitch = 60, tile = 36, icon = 36, pad = 12; };
    void configure(float x, float y, float w, int slots, Style st);
    // new results; returns true when anything visible changed (CB-30: same rows → nothing)
    bool set(std::vector<search::Row> &&rows);
    const std::vector<search::Row> &rows() const { return rows_; }
    int count() const { return int(rows_.size()); }
    int selected() const { return sel_; }
    void select(int i, bool animate = true);
    void move(int d, bool wrap);
    int hit(float x, float y) const;
    // pointer: a real move selects the row under it (CB-13); returns true when the selection changed
    bool pointer_motion(float x, float y);
    void pointer_leave();
    float height_for(int n) const { return n <= 0 ? 0 : (n - 1) * st_.pitch + st_.row_h; }
    Rect row_rect(int i) const { return Rect{x_, y_ + i * st_.pitch, w_, st_.row_h}; }
    void scale_changed(float s);
    void paint(Canvas &c, const Rect &dirty);
    // called from the surface's animating(): invalidates what moves, true while something does
    bool tick();
    std::function<void(const Rect &)> invalidate;

private:
    struct Slot {
        TextLayout title, sub;
        kit::Tween fade;          // 0 = 45 % / 5 px down, 1 = settled
        bool filled = false;
    };
    std::vector<search::Row> rows_;
    std::vector<Slot> slots_;
    Style st_;
    float x_ = 0, y_ = 0, w_ = 0, scale_ = 1;
    int sel_ = 0, hover_ = -1;
    float last_px_ = -1, last_py_ = -1;
    kit::Tween pill_;
    bool pill_shown_ = false;
    void layout_slot(int i);
    void inval_row(int i);
};

} // namespace ds
