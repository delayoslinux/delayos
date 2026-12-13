// 하는 일: 시작 메뉴 안의 "모든 앱" 목록 (예전 AllAppsList.qml). #, A–Z, ㄱ–ㅎ 묶음 머리글과 앱 줄,
//          머리글을 누르면 글자 표(7 열)가 열려 그 묶음으로 뛰어가요. 겹치는 스크롤바, 키보드 선택 막대.
//          보이는 줄만 그리고, 줄 글자/아이콘은 처음 보일 때 만들어요.
// 부르는 곳: start/start.cpp.
#pragma once
#include <functional>
#include <vector>
#include "search/apps.h"
#include "search/kit.h"
#include "wl/wl.h"

namespace ds {

class AppList {
public:
    enum class Out { None, Used, ToField, ToPower, ToBack, TypeAhead };
    void configure(const Rect &view) { view_ = view; clamp_scroll(); }
    void rebuild_if_changed();          // AA-06
    void reset();                       // top, no selection, letter grid closed
    bool letters_open() const { return letters_; }
    void close_letters();
    bool focused = false;               // the list has key focus (selection shown, AA-09)
    void focus_first() { focused = true; if (sel_ < 0) select(first_app()); else select(sel_); }
    Out key(const KeyEvent &e);
    void paint(Canvas &c, const Rect &dirty, float alpha, float dy);
    void pointer_motion(float x, float y);
    void pointer_leave();
    void pointer_button(uint32_t b, bool pressed, float x, float y);
    void axis(float dy);
    bool tick();
    void scale_changed(float s) { scale_ = s; for (auto &e : ent_) e.laid = false; }
    std::function<void(const Rect &)> invalidate;
    std::function<void(const apps::App &)> launch;

private:
    struct Ent { int group; const apps::App *app; float y, h; TextLayout label; bool laid = false; };
    std::vector<Ent> ent_;
    std::vector<int> group_first_;      // group -> entry index of its header (-1 when empty)
    uint32_t gen_ = 0;
    Rect view_{};
    float scale_ = 1, content_h_ = 0, scroll_ = 0;
    int hover_ = -1, press_ = -1, sel_ = -1;
    kit::Tween sel_y_, bar_w_;
    bool letters_ = false;
    int lhover_ = -1, lkey_ = 0;
    TextLayout letter_lay_[41];
    bool bar_hover_ = false, bar_drag_ = false;
    float drag_y0_ = 0, drag_s0_ = 0;
    void build();
    void lay(Ent &e);
    void clamp_scroll();
    void scroll_to(float s);
    void ensure_visible(int i);
    void select(int i);
    int first_app() const;
    int at(float x, float y) const;
    Rect letter_cell(int g) const;
    Rect bar_rect() const;
    void jump(int group);
    void inval() { if (invalidate) invalidate(view_); }
};

} // namespace ds
