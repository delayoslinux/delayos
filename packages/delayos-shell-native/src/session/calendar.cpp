// 하는 일: 달력 팝업 "calendar" (CA-01..11): 오늘 날짜 머리, 달 이동(^ v, ↑ ↓, 휠), "오늘" 링크, 요일 줄, 7x6 날짜 칸.
//          열려 있는 동안만 분 단위 시계(Loop::on_minute)로 날짜가 바뀌었는지 봐요. 닫혀 있으면 깨어나지 않아요.
// 부르는 곳: 바 시계 단추 (S1), delay-shell toggle/show/hide calendar.
#include "core/config.h"
#include "core/i18n.h"
#include "core/loop.h"
#include "session/kit.h"
#include "ui/popup.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ds::s3 {
namespace {
constexpr float kW = 295, kH = 309, kPad = 14, kGridW = 267, kCellH = 34;

bool ko() { return !strcmp(i18n::lang(), "ko"); }
const char *kMonthsEn[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
const char *kDaysEn[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
const char *kDaysKo[] = {"일요일", "월요일", "화요일", "수요일", "목요일", "금요일", "토요일"};
const char *kNarrowKo[] = {"일", "월", "화", "수", "목", "금", "토"};
const char *kNarrowEn[] = {"S", "M", "T", "W", "T", "F", "S"};

int days_in(int y, int m) {   // m 0..11
    static const int d[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 1 && ((y % 4 == 0 && y % 100) || y % 400 == 0)) return 29;
    return d[m];
}
int weekday(int y, int m, int d) {   // 0 = Sunday
    tm t{};
    t.tm_year = y - 1900; t.tm_mon = m; t.tm_mday = d; t.tm_hour = 12;
    mktime(&t);
    return t.tm_wday;
}

class Calendar : public Popup {
public:
    Calendar() : Popup([] {
        LayerSpec s;
        s.layer = LayerSpec::Top;
        s.anchor = LayerSpec::AnchorBottom | LayerSpec::AnchorRight;
        s.width = int(kW); s.height = int(kH);
        s.margin[1] = 12; s.margin[2] = 10;
        s.ns = "delayos-popup";
        return s;
    }()) {}

    int ty_ = 0, tm_ = 0, td_ = 0;     // today
    int vy_ = 0, vm_ = 0;              // shown month
    int first_wd_ = 0;                 // CA-05: Sunday for ko_KR / en_US
    int minute_ = -1;
    float wheel_ = 0;
    int hover_ = -1, press_ = -1;      // 0..41 cells, 100 today-link, 101 up, 102 down
    Anim swap_;
    int swap_dir_ = 0;
    TextLayout head_, month_, today_, wd_[7], num_[42];
    bool out_[42];

    void today() {
        time_t now = time(nullptr);
        tm t;
        localtime_r(&now, &t);
        ty_ = t.tm_year + 1900; tm_ = t.tm_mon; td_ = t.tm_mday;
    }
    void opened() override {
        int oy = ty_, om = tm_, od = td_;
        today();
        vy_ = ty_; vm_ = tm_;                // CA-09: reset to the current month
        hover_ = press_ = -1;
        swap_ = Anim();
        std::string layout = config::get("delayosrc", "Shell", "layout", "taskbar");
        bool top = layout == "dock";
        spec_.anchor = (top ? LayerSpec::AnchorTop : LayerSpec::AnchorBottom) | LayerSpec::AnchorRight;
        set_margin(top ? 6 : 0, 12, top ? 0 : 10, 0);
        if (minute_ < 0) minute_ = Loop::get().on_minute([this] {
            int d = td_;
            today();
            if (d != td_) { texts(); invalidate(); }
        });
        if (oy != ty_ || om != tm_ || od != td_ || head_.str().empty()) texts(); else month_texts();
    }
    void about_to_hide() override {
        if (minute_ >= 0) { Loop::get().off_minute(minute_); minute_ = -1; }
    }
    void resized() override { texts(); }

    void texts() {
        float s = scale();
        char b[128];
        int wd = weekday(ty_, tm_, td_);
        if (ko()) snprintf(b, sizeof b, "%d년 %d월 %d일 %s", ty_, tm_ + 1, td_, kDaysKo[wd]);
        else snprintf(b, sizeof b, "%s, %s %d, %d", kDaysEn[wd], kMonthsEn[tm_], td_, ty_);
        head_.set(b, 15, Weight::SemiBold, s, kW - 2 * kPad);
        today_.set(_("Today"), 12, Weight::Normal, s);
        for (int i = 0; i < 7; i++) wd_[i].set(ko() ? kNarrowKo[(i + first_wd_) % 7] : kNarrowEn[(i + first_wd_) % 7], 11, Weight::Normal, s);
        month_texts();
    }
    void month_texts() {
        float s = scale();
        char b[64];
        if (ko()) snprintf(b, sizeof b, "%d년 %d월", vy_, vm_ + 1);
        else snprintf(b, sizeof b, "%s %d", kMonthsEn[vm_], vy_);
        month_.set(b, 13, Weight::SemiBold, s);
        int lead = (weekday(vy_, vm_, 1) - first_wd_ + 7) % 7;
        int py = vm_ ? vy_ : vy_ - 1, pm = vm_ ? vm_ - 1 : 11;
        int pd = days_in(py, pm), n = days_in(vy_, vm_);
        for (int i = 0; i < 42; i++) {
            int d = i - lead + 1;
            out_[i] = d < 1 || d > n;
            if (d < 1) d += pd; else if (d > n) d -= n;
            snprintf(b, sizeof b, "%d", d);
            num_[i].set(b, 12, Weight::Normal, s);
        }
        // the today circle uses DemiBold
        if (vy_ == ty_ && vm_ == tm_) { snprintf(b, sizeof b, "%d", td_); num_[lead + td_ - 1].set(b, 12, Weight::SemiBold, s); }
    }

    // geometry
    float y_month() const { return kPad + head_.height() + 10; }
    float y_wd() const { return y_month() + 24 + 6; }
    float y_grid() const { return y_wd() + wd_[0].height() + 4; }
    float cell_w() const { return kGridW / 7.f; }
    Rect cell(int i) const { return {kPad + (i % 7) * cell_w(), y_grid() + (i / 7) * kCellH, cell_w(), kCellH}; }
    Rect up_r() const { return {kW - kPad - 22 - 4 - 22, y_month() + 1, 22, 22}; }
    Rect down_r() const { return {kW - kPad - 22, y_month() + 1, 22, 22}; }
    Rect today_r() const { return {up_r().x - 8 - today_.width(), y_month(), today_.width(), 24}; }
    bool on_today_month() const { return vy_ == ty_ && vm_ == tm_; }
    Rect hot(int h) const {
        if (h >= 0 && h < 42) return cell(h);
        if (h == 100) return today_r();
        if (h == 101) return up_r();
        if (h == 102) return down_r();
        return {};
    }
    int hit(float x, float y) const {
        for (int h : {101, 102}) if (hot(h).contains(x, y)) return h;
        if (!on_today_month() && today_r().contains(x, y)) return 100;
        for (int i = 0; i < 42; i++) if (cell(i).contains(x, y)) return i;
        return -1;
    }

    void paint(Canvas &c, const Rect &) override {
        const auto &t = theme::get();
        surface_bg(c, kW, kH, theme::T::rXl, glass_dark(), rim(), true);
        c.text(head_, kPad, kPad + head_.ascent(), text1());
        float ym = y_month();
        c.text(month_, kPad, baseline_mid(month_, ym, 24), text1());
        if (!on_today_month()) c.text(today_, today_r().x, baseline_mid(today_, ym, 24), hover_ == 100 ? t.accent : text2());
        for (int h : {101, 102}) {
            Rect r = hot(h);
            if (hover_ == h) c.round(r, theme::T::rSm, hover_strong());
            glyph(c, h == 101 ? "chevron-up" : "chevron-down", r, 14, text2());
        }
        for (int i = 0; i < 7; i++) {
            Rect r{kPad + i * cell_w(), y_wd(), cell_w(), wd_[i].height()};
            c.text(wd_[i], r.x + (r.w - wd_[i].width()) / 2, r.y + wd_[i].ascent(), text3());
        }
        // CA-08: new days settle from 50 % and 10 px on the side they come from
        float a = 1, dy = 0;
        if (swap_.ms) {
            float p = theme::ease_out(swap_.t());
            a = .5f + .5f * p;
            dy = swap_dir_ * 10 * (1 - p);
        }
        int today_i = -1;
        if (on_today_month()) today_i = (weekday(vy_, vm_, 1) - first_wd_ + 7) % 7 + td_ - 1;
        for (int i = 0; i < 42; i++) {
            Rect r = cell(i);
            r.y += dy;
            Rect circ{r.x + (r.w - 28) / 2, r.y + (r.h - 28) / 2, 28, 28};
            float al = a * (out_[i] ? .35f : 1);
            if (i == today_i) c.round(circ, 14, t.accent.with_alpha(a));
            else if (i == hover_) c.round(circ, 14, hover_strong().with_alpha(a));
            Color fc = i == today_i ? text_on_accent() : text1();
            c.text(num_[i], r.x + (r.w - num_[i].width()) / 2, baseline_mid(num_[i], r.y, r.h), fc.with_alpha(al));
        }
    }
    bool animating() override { return swap_.running(); }

    void go(int dir) {
        vm_ += dir;
        if (vm_ < 0) { vm_ = 11; vy_--; } else if (vm_ > 11) { vm_ = 0; vy_++; }
        swap_dir_ = dir;               // next comes from below, previous from above
        swap_.start(theme::get().ms(150));
        month_texts();
        invalidate();
    }
    void pointer_motion(float x, float y) override {
        int h = hit(x, y);
        if (h == hover_) return;
        if (hover_ >= 0) invalidate(hot(hover_).inset(-2));
        hover_ = h;
        if (h >= 0) invalidate(hot(h).inset(-2));
    }
    void pointer_leave() override { pointer_motion(-1, -1); }
    void pointer_button(uint32_t b, bool pressed, float x, float y) override {
        if (b != BTN_LEFT) return;
        int h = hit(x, y);
        if (pressed) { press_ = h; return; }
        if (h != press_) return;
        if (h == 101) go(-1);
        else if (h == 102) go(+1);
        else if (h == 100) { vy_ = ty_; vm_ = tm_; swap_ = Anim(); month_texts(); invalidate(); }
        // CA-10: day cells are not clickable
    }
    void pointer_axis(float dx, float dy) override {
        if (dy == 0 || std::fabs(dx) > std::fabs(dy)) return;   // horizontal ignored
        wheel_ += dy;
        // one month per notch (10 units here = 120 wheel units), touchpad deltas accumulated
        while (wheel_ >= 10) { wheel_ -= 10; go(+1); }
        while (wheel_ <= -10) { wheel_ += 10; go(-1); }
    }
    void key(const KeyEvent &e) override {
        if (e.pressed && e.sym == XKB_KEY_Up) { go(-1); return; }
        if (e.pressed && e.sym == XKB_KEY_Down) { go(+1); return; }
        Popup::key(e);   // Esc closes
    }
};
}
DS_POPUP("calendar", Calendar);
}
