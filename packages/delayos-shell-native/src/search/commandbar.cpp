// 하는 일: 명령 표시줄 팝업 "commandbar" (Meta+S, Meta+Q, Meta+R ">", 바의 검색 버튼, 바탕 화면에서 타자).
//          빈 칸이면 자주 쓰는 앱, 글자를 치면 검색 결과(최대 7 + 웹 검색), ">" 로 시작하면 터미널 명령 한 줄.
//          바탕 화면 타자(krunner-shim)가 한글 입력기 상태에서 영문으로 오면 두벌식으로 직접 조합해요 (CB-16..18).
// 부르는 곳: 팝업 등록부 (DS_POPUP "commandbar"), delay-shell toggle|show|hide|query commandbar.
#include "core/i18n.h"
#include "start/unload.h"
#include "search/apps.h"
#include "search/calc.h"
#include "search/engine.h"
#include "search/field.h"
#include "search/hangul.h"
#include "search/ime.h"
#include "search/kit.h"
#include "search/rows.h"
#include "ui/popup.h"
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ds {
namespace {
constexpr int kW = 644, kSlots = 8;
constexpr float kRowsY = 61;

class CommandBar : public Popup {
public:
    CommandBar() : Popup([] {
        LayerSpec s;
        s.anchor = LayerSpec::AnchorTop;
        s.width = kW;
        s.height = height_for(0);
        s.exclusive = -1;          // margins count from the screen edge, not from the dock's reserved strip
        s.ns = "delayos-popup";
        return s;
    }()) {
        list_.configure(6, kRowsY, kW - 12, kSlots, ResultList::Style{52, 52, 32, 32, 10});
        list_.invalidate = [this](const Rect &r) { invalidate(r); };
        field_.changed = [this] { text_changed(); };
        field_.moved = [this] { invalidate(field_rect()); ime::update(this); };
        ime::attach(this, [this]() -> TextField * { return own_ ? nullptr : &field_; });
        rates_ = calc::rates_changed.connect([this] { if (visible()) refresh(); });
        apps_ = apps::changed.connect([this] { if (visible()) refresh(); });
    }
    ~CommandBar() override {
        ime::detach(this);
        calc::rates_changed.disconnect(rates_);
        apps::changed.disconnect(apps_);
    }

    static int height_for(int n) { return 6 + 48 + (n > 0 ? 7 + n * 52 + 6 : 6); }

    void opened() override {
        unload::cancel("commandbar");
        // CB-04: cleared field, first row, no desktop-typing state
        own_ = false;
        latin_.clear();
        prev_query_.clear();
        field_.read_only = false;
        ime::suspend(this, false);
        field_.clear();
        place();
        refresh();
    }

    void query(std::string_view text) override {
        if (!text.empty() && uint8_t(text[0]) == 0x1E) {
            // CB-16: Latin keys while the Hangul IME is on: compose them ourselves
            std::string lat(text.substr(1));
            if (own_ && !prev_query_.empty() && lat.rfind(prev_query_, 0) == 0 && latin_.rfind(prev_query_, 0) == 0)
                lat += latin_.substr(prev_query_.size());
            prev_query_ = std::string(text.substr(1));
            own_ = true;
            latin_ = lat;
            field_.read_only = true;
            ime::suspend(this, true);
            field_.set_text(hangul::from_keys(latin_));
            return;
        }
        std::string t(text);
        // CB-15: keys already typed into the field after the previous text are kept
        if (!prev_query_.empty() && t.rfind(prev_query_, 0) == 0 && field_.text().rfind(prev_query_, 0) == 0)
            t += field_.text().substr(prev_query_.size());
        prev_query_ = std::string(text);
        if (own_) end_own();
        field_.set_text(t);
    }

    void about_to_hide() override { unload::later("commandbar"); }   // buffers go back 20 s after closing
    void resized() override {
        const float s = scale();
        field_.layout(theme::T::fsRow, s);
        kit::set_text(placeholder_, _("Search apps, settings and the web"), theme::T::fsRow, Weight::Normal, s);
        kit::set_text(chip_, "Enter", theme::T::fsTiny, Weight::Normal, s);
        list_.scale_changed(s);
        place();
    }

    void paint(Canvas &c, const Rect &dirty) override {
        kit::Prof prof_("paint-commandbar");
        const kit::Pal &p = kit::pal();
        kit::frame(c, float(w_), float(h_), theme::T::rXl);
        Rect fr = field_rect();
        kit::glyph(c, "search", fr.x + 12 + 8, fr.y + fr.h / 2, 16, p.text2);
        // "Enter" chip at the right: 11 px text2 on buttonBg, radius rXs, padding 6 x 2
        float cw = chip_.width() + 12, ch = chip_.height() + 4;
        Rect chip{fr.x + fr.w - 12 - cw, fr.y + (fr.h - ch) / 2, cw, ch};
        c.round(chip, theme::T::rXs, p.buttonBg);
        kit::text_mid(c, chip_, chip.x + 6, chip.y + ch / 2, p.text2);
        Rect tb{fr.x + 12 + 16 + 10, fr.y, chip.x - 12 - (fr.x + 12 + 16 + 10), fr.h};
        field_.paint(c, tb, dirty, p.text1, p.text3, p.accentSoft, &placeholder_);
        if (list_.count() > 0) c.fill(Rect{0, 57, float(w_), 1}, p.dark ? Color::white(.06f) : Color::white(.40f));
        list_.paint(c, dirty);
    }

    bool animating() override { return list_.tick(); }

    void key(const KeyEvent &e) override {
        if (!e.pressed) return Popup::key(e);
        if (own_) {
            bool shift_only = e.sym == XKB_KEY_Shift_L || e.sym == XKB_KEY_Shift_R;
            if (shift_only) return;
            char ch = e.utf8[0];
            bool letter = !e.ctrl && !e.alt && !e.super && ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')) && !e.utf8[1];
            if (letter) { latin_ += ch; field_.set_text(hangul::from_keys(latin_)); return; }
            end_own();   // CB-18: any other key ends our own composition, then acts as usual
        }
        switch (e.sym) {
        case XKB_KEY_Down: case XKB_KEY_Tab: list_.move(1, true); return;
        case XKB_KEY_Up: case XKB_KEY_ISO_Left_Tab: list_.move(-1, true); return;
        case XKB_KEY_Return: case XKB_KEY_KP_Enter: activate(list_.selected()); return;
        case XKB_KEY_Escape: close(); return;
        default: break;
        }
        if (field_.key(e)) return;
        Popup::key(e);
    }

    void keyboard_leave() override {
        if (own_) end_own();   // CB-18: losing focus ends it too
        Popup::keyboard_leave();
    }
    void pointer_motion(float x, float y) override { list_.pointer_motion(x, y); }
    void pointer_leave() override { list_.pointer_leave(); }
    void pointer_button(uint32_t b, bool pressed, float x, float y) override {
        if (pressed || b != 0x110) return;   // BTN_LEFT, on release
        int i = list_.hit(x, y);
        if (i >= 0) activate(i);
    }

private:
    TextField field_;
    TextLayout placeholder_, chip_;
    ResultList list_;
    bool own_ = false;
    std::string latin_, prev_query_;
    int rates_ = 0, apps_ = 0;

    Rect field_rect() const { return Rect{6, 6, float(w_ - 12), 48}; }

    kit::Placed placed_;
    void place() {
        kit::Size sc = kit::screen_of(*this);
        int top = int(sc.h * 225.f / 1080.f);
        if (!placed_.changed(0, 0, top, 0, 0, 0)) return;
        set_margin(top, 0, 0, 0);   // CB-03: centred, top at 225/1080 of the height
    }

    void end_own() {
        own_ = false;
        latin_.clear();
        field_.read_only = false;
        ime::suspend(this, false);
        invalidate(field_rect());
    }

    void text_changed() {
        invalidate(field_rect());
        ime::update(this);
        refresh();
    }

    void refresh() {
        std::vector<search::Row> rows;
        const std::string &q = field_.display();
        size_t a = q.find_first_not_of(" \t");
        if (a != std::string::npos && q[a] == '>') {
            // CB-11: command mode
            std::string cmd = q.substr(a + 1);
            size_t s = cmd.find_first_not_of(" \t");
            cmd = s == std::string::npos ? "" : cmd.substr(s);
            while (!cmd.empty() && cmd.back() == ' ') cmd.pop_back();
            if (!cmd.empty()) {
                search::Row r;
                r.kind = search::Kind::Command;
                r.title = cmd;
                r.subtitle = _("Run in the terminal");
                r.glyph = "code";
                r.target = cmd;
                rows.push_back(std::move(r));
            }
        } else if (a == std::string::npos) {
            suggestions(rows);
        } else {
            kit::Prof pq("cb-query");
            search::query(q, kSlots - 1, true, rows);
        }
        int n = int(rows.size());
        bool changed;
        { kit::Prof pr("cb-rows"); changed = list_.set(std::move(rows)); }
        int want = height_for(n);
        if (want != h_ || spec_.height != want) { set_size(kW, want); invalidate(); }
        else if (changed) invalidate(Rect{0, 56, float(w_), 2});
    }

    // CB-09: popular apps, else DelayOS favourites
    void suggestions(std::vector<search::Row> &rows) {
        auto add = [&rows](const apps::App *a) {
            for (auto &r : rows) if (r.app == a) return;
            search::Row r;
            r.kind = search::Kind::App;
            r.title = a->name;
            r.subtitle = a->generic.empty() ? a->comment : a->generic;
            r.icon = a->icon;
            r.app = a;
            r.target = a->id;
            rows.push_back(std::move(r));
        };
        for (const apps::App *a : apps::popular(kSlots)) add(a);
        if (rows.empty())
            for (const char *k : {"files", "notepad", "calculator", "settings", "taskmanager", "terminal", "android", "snip"})
                if (const apps::App *a = apps::resolve_key(k)) add(a);
        if (rows.size() > size_t(kSlots)) rows.resize(kSlots);
    }

    void activate(int i) {
        if (i < 0 || i >= list_.count()) return;
        search::Row r = list_.rows()[size_t(i)];
        close();
        search::activate(r);
    }
};
} // namespace
DS_POPUP("commandbar", CommandBar);
} // namespace ds
