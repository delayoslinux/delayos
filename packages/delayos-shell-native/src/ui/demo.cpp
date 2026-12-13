// 하는 일: 예시 팝업 "demo" (delay-shell-native 개발용: delay-shell show demo 대신 신호로 열어요).
//          새 팝업을 만들 때 보는 가장 작은 본보기예요: 크기, 위치, 글자 캐시, 손상 영역, 키 처리.
// 부르는 곳: 등록만 됨 (DS_POPUP). 기본 셸 동작에는 영향 없음.
#include "core/i18n.h"
#include "gfx/text.h"
#include "ui/popup.h"
#include "ui/theme.h"
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ds {
namespace {
const char *kRows[] = {"파일 탐색기 File Explorer", "設定 スクリーンショット", "Терминал", "עברית שלום", "مرحبا بالعالم", "हिन्दी नमस्ते", "ภาษาไทย", "😀 👍 Emoji"};
constexpr int kN = sizeof kRows / sizeof *kRows;

class Demo : public Popup {
public:
    Demo() : Popup([] {
        LayerSpec s;
        s.anchor = LayerSpec::AnchorBottom;
        s.width = 640; s.height = 420;
        s.margin[2] = 8;
        s.ns = "delayos-popup";
        s.blur = true;
        return s;
    }()) {}
    void resized() override {
        title_.set(_("Search apps, settings and the web"), theme::T::fsBody, Weight::Normal, scale(), 560);
        for (int i = 0; i < kN; i++) rows_[i].set(kRows[i], theme::T::fsRow, Weight::Normal, scale(), 560);
    }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = theme::get();
        c.round(Rect{0, 0, float(w_), float(h_)}, theme::T::rXl, t.dark ? Color::rgb(0x202024, .96f) : Color::rgb(0xF6F6F8, .96f));
        c.round(Rect{16, 16, float(w_ - 32), 40}, 20, t.hover());
        c.text(title_, 32, 36 + title_.ascent() / 2 - 2, t.text());
        for (int i = 0; i < kN; i++) {
            Rect r{16, 68 + i * 42.f, float(w_ - 32), 40};
            if (i == sel_) c.round(r, theme::T::rSm, t.hover());
            c.text(rows_[i], 32, r.y + 20 + rows_[i].ascent() / 2 - 2, t.text());
        }
    }
    void key(const KeyEvent &e) override {
        if (!e.pressed) return Popup::key(e);
        int o = sel_;
        if (e.sym == XKB_KEY_Down) sel_ = (sel_ + 1) % kN;
        else if (e.sym == XKB_KEY_Up) sel_ = (sel_ + kN - 1) % kN;
        else return Popup::key(e);
        invalidate(Rect{16, 68 + o * 42.f, float(w_ - 32), 40});
        invalidate(Rect{16, 68 + sel_ * 42.f, float(w_ - 32), 40});
    }
private:
    TextLayout title_, rows_[kN];
    int sel_ = 0;
};
}
DS_POPUP("demo", Demo);
}
