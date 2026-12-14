// 하는 일: 열린 앱이 있을 때 로그아웃·다시 시작·시스템 종료 전에 한 번 묻는 작은 확인 창 "sessionconfirm" (G12).
//          열린 앱 이름을 보여 주고 [취소] [동작] 단추를 둬요. 앱이 하나도 없으면 묻지 않고 바로 해요.
// 부르는 곳: session/session.cpp (logout/reboot/shutdown 이 confirm 을 거쳐요).
#include "bar/tasks.h"
#include "core/i18n.h"
#include "search/kit.h"
#include "session/kit.h"
#include "session/session.h"
#include "ui/popup.h"
#include <algorithm>
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ds::s3 {
namespace {
constexpr float kW = 400, kPad = 24, kBtnH = 34, kBtnW = 132;
int g_kind = 0;                 // 0 sign out, 1 restart, 2 shut down
void (*g_run)() = nullptr;

std::vector<std::string> open_apps() {
    std::vector<std::string> v;
    for (auto *w : tasks::all()) {
        if (!w->ready || w->skip_taskbar()) continue;
        std::string t = w->title.empty() ? w->app_id : w->title;
        if (!t.empty() && std::find(v.begin(), v.end(), t) == v.end()) v.push_back(t);
    }
    return v;
}

class SessionConfirm : public Popup {
public:
    SessionConfirm() : Popup([] {
        LayerSpec s;
        s.layer = LayerSpec::Overlay;
        s.width = int(kW); s.height = 200;
        s.keyboard = LayerSpec::KbExclusive;
        s.ns = "delayos-popup";
        s.shadow = true;
        return s;
    }()) {}

    void opened() override {
        hover_ = press_ = -1;
        kb_ = 0;   // Enter on the safe button by default
        layout();
    }
    void resized() override { layout(); }

    void paint(Canvas &c, const Rect &) override {
        const ds::kit::Pal &p = ds::kit::pal();
        float w = float(w_), h = float(h_);
        c.clear(Rect{0, 0, w, h});
        c.round(Rect{0, 0, w, h}, theme::T::rLg, p.rim);
        c.round(Rect{1, 1, w - 2, h - 2}, theme::T::rLg - 1, p.glass);
        float y = kPad;
        c.text(title_, kPad, y + title_.ascent(), p.text1);
        y += title_.height() + 8;
        body_.draw(c, kPad, y, p.text2);
        y += body_.height() + 6;
        for (auto &l : apps_) { c.text(l, kPad + 10, y + l.ascent(), p.text1); y += l.height() + 3; }
        for (int i = 0; i < 2; i++) {
            Rect r = btn(i);
            bool acc = i == 1;
            Color bg = acc ? (g_kind == 0 ? p.accent : Color::rgb(0xC42B1C)) : p.buttonBg;
            if (i == hover_ || i == press_) bg = acc ? bg.with_alpha(.88f) : p.hoverStrong;
            c.round(r, theme::T::rSm, bg);
            if (i == kb_) c.border(r.inset(-2), theme::T::rSm + 2, 2, p.accent);
            const TextLayout &t = btn_t_[i];
            c.text(t, r.x + (r.w - t.width()) / 2, r.y + r.h / 2 + t.ascent() / 2 - 1.5f, acc ? Color::rgb(0xFFFFFF) : p.text1);
        }
    }
    void pointer_motion(float x, float y) override {
        int h = -1;
        for (int i = 0; i < 2; i++) if (btn(i).contains(x, y)) h = i;
        if (h != hover_) { hover_ = h; hand_cursor(h >= 0); invalidate(); }
    }
    void pointer_leave() override { if (hover_ >= 0) { hover_ = -1; hand_cursor(false); invalidate(); } }
    void pointer_button(uint32_t b, bool pressed, float x, float y) override {
        if (b != BTN_LEFT) return;
        int h = -1;
        for (int i = 0; i < 2; i++) if (btn(i).contains(x, y)) h = i;
        if (pressed) { press_ = h; invalidate(); return; }
        int pr = press_;
        press_ = -1;
        invalidate();
        if (pr >= 0 && pr == h) choose(h);
    }
    void key(const KeyEvent &e) override {
        if (!e.pressed) return;
        switch (e.sym) {
        case XKB_KEY_Escape: close(); return;
        case XKB_KEY_Tab: case XKB_KEY_ISO_Left_Tab: case XKB_KEY_Left: case XKB_KEY_Right:
            kb_ = 1 - kb_; invalidate(); return;
        case XKB_KEY_Return: case XKB_KEY_KP_Enter: case XKB_KEY_space: choose(kb_); return;
        default: Popup::key(e);
        }
    }

private:
    TextLayout title_, btn_t_[2];
    TextBlock body_;
    std::vector<TextLayout> apps_;
    int hover_ = -1, press_ = -1, kb_ = 0;

    Rect btn(int i) const {
        float y = float(h_) - kPad - kBtnH;
        float x1 = float(w_) - kPad - kBtnW;
        return i == 1 ? Rect{x1, y, kBtnW, kBtnH} : Rect{x1 - 8 - kBtnW, y, kBtnW, kBtnH};
    }
    void layout() {
        float s = scale() > 0 ? scale() : 1;
        static const char *titles[] = {"Sign out?", "Restart?", "Shut down?"};
        static const char *acts[] = {"Sign out", "Restart", "Shut down"};
        title_.set(_(titles[g_kind]), 17, Weight::SemiBold, s, kW - 2 * kPad);
        body_.set(_("These apps are still open. Unsaved work may be lost."), 13, Weight::Normal, s, kW - 2 * kPad, 3);
        auto names = open_apps();
        apps_.clear();
        for (size_t i = 0; i < names.size() && i < 5; i++) {
            TextLayout t;
            t.set("• " + names[i], 13, Weight::Normal, s, kW - 2 * kPad - 10);
            apps_.push_back(std::move(t));
        }
        if (names.size() > 5) {
            char b[64];
            snprintf(b, sizeof b, _("and %d more"), int(names.size() - 5));
            TextLayout t;
            t.set(b, 13, Weight::Normal, s, kW - 2 * kPad - 10);
            apps_.push_back(std::move(t));
        }
        btn_t_[0].set(_("Cancel"), 13, Weight::Normal, s, kBtnW - 12);
        btn_t_[1].set(_(acts[g_kind]), 13, Weight::SemiBold, s, kBtnW - 12);
        float h = kPad + title_.height() + 8 + body_.height() + 6;
        for (auto &l : apps_) h += l.height() + 3;
        h += 18 + kBtnH + kPad;
        if (int(h + .5f) != h_) set_size(int(kW), int(h + .5f));
        invalidate();
    }
    void choose(int i) {
        close();
        if (i == 1 && g_run) g_run();
    }
};
}

// session/session.cpp: run at once without open apps, otherwise after the user says yes
bool confirm_session_action(int kind, void (*run)()) {
    if (open_apps().empty()) return false;
    g_kind = kind;
    g_run = run;
    popups::show("sessionconfirm");
    return true;
}
}
DS_POPUP("sessionconfirm", ds::s3::SessionConfirm);
