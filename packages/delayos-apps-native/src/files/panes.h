// 하는 일: 세부 정보 창, 빠른 보기, 속성·드라이브 속성 대화 상자 (S2 초안에서).
// 부르는 곳: src/files/main.cpp.
#pragma once
#include "uiparts.h"
#include "core/drives.h"
#include "core/info.h"

namespace dsf {
// a widget that paints itself through a function (small custom parts inside Boxes)
class Painter : public Widget {
public:
    explicit Painter(std::function<void(Canvas &, const Rect &)> f, float w = -1, float h = -1) : fn(std::move(f)) {
        fixed_w = w;
        fixed_h = h;
    }
    void paint(Canvas &c, const Rect &d) override { if (fn) fn(c, rect); paint_children(c, d); }
    std::function<void(Canvas &, const Rect &)> fn;
};

class DetailsPane : public Widget {
public:
    explicit DetailsPane(Backend &b);
    std::function<void(const std::string &)> open_requested, rename_requested;
    std::function<void()> more_requested;
    std::function<void(const std::string &)> toast;
    std::string path;
    void show_for(const std::string &path, bool picked, bool in_trash);
    void refresh();
    void arrange() override;
    void paint(Canvas &c, const Rect &d) override;
private:
    Backend &b_;
    bool picked_ = false, in_trash_ = false;
    core::info::Info info_;
    Scroll *scroll_ = nullptr;
    void build();
};

class HomePage : public Widget {
public:
    explicit HomePage(Backend &b);
    std::function<void(const std::string &)> navigate, open_file, drive_menu;
    std::function<void(const core::drives::Drive &)> open_drive;
    void refresh();
    void arrange() override;
private:
    Backend &b_;
    Scroll *scroll_ = nullptr;
    std::string sel_;
};

// QuickLook: Space on a selection
class QuickLook;
QuickLook *quicklook_show(Window *w, Backend &b, const std::string &path, std::function<void(const std::string &)> open_requested);
bool quicklook_shown();
void quicklook_hide();

void show_props(Window *w, Backend &b, const std::string &path);
void show_drive_props(Window *w, const std::string &path);

} // namespace dsf
