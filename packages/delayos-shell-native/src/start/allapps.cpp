// 하는 일: 전체 화면 모든 앱 "allapps" (시작 메뉴의 "모든 앱" 이 격자 모양일 때, delay-shell toggle allapps).
//          어두운 바탕 + 위아래 그늘, 가운데 검색 칸, 이름순(한국어 정렬) 앱 격자. 글자를 치면 바로 걸러요.
//          닫힌 뒤 20 초면 아이콘 목록을 내려놔요 (AA-31).
// 부르는 곳: 팝업 등록부 (DS_POPUP "allapps"), start/start.cpp (격자 모양일 때).
#include "core/i18n.h"
#include "search/apps.h"
#include "search/field.h"
#include "search/ime.h"
#include "search/kit.h"
#include "start/unload.h"
#include "ui/popup.h"
#include <algorithm>
#include <cmath>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ds {
namespace {
constexpr float kCellW = 149, kCellH = 137, kTile = 112;

class AllApps : public Popup {
public:
    AllApps() : Popup([] {
        LayerSpec s;
        s.layer = LayerSpec::Overlay;
        s.anchor = LayerSpec::AnchorTop | LayerSpec::AnchorBottom | LayerSpec::AnchorLeft | LayerSpec::AnchorRight;
        s.exclusive = -1;
        s.ns = "delayos-dashboard";
        return s;
    }()) {
        field_.changed = [this] { filter(); invalidate(); ime::update(this); };
        field_.moved = [this] { invalidate(pill()); ime::update(this); };
        ime::attach(this, [this]() -> TextField * { return &field_; });
        conn_ = apps::changed.connect([this] { gen_ = 0; if (visible()) { build(); filter(); invalidate(); } });
    }
    ~AllApps() override { ime::detach(this); apps::changed.disconnect(conn_); }

    void opened() override {
        unload::cancel("allapps");
        // AA-22: cleared search, list rebuilt if the apps changed, content fades in, field focused
        if (gen_ != apps::generation() || all_.empty()) build();
        field_.clear();
        sel_ = -1;
        scroll_ = 0;
        const auto &t = theme::get();
        if (t.motion > 0) fade_.go(1.f, 150, 0.f); else fade_.set(1.f);
    }
    void about_to_hide() override {
        unload::later("allapps", [this] { std::vector<Item>().swap(all_); std::vector<int>().swap(shown_); gen_ = 0; });
    }

    void resized() override {
        float s = scale();
        field_.layout(theme::T::fsBody, s);
        kit::set_text(ph_, _("Search"), theme::T::fsSmall, Weight::Normal, s);
        kit::set_text(empty_, kit::tr_ctx("allapps\004No results", "No results"), 14, Weight::Normal, s);
        for (auto &it : all_) it.laid = false;
        layout();
    }

    bool animating() override {
        bool a = false;
        if (fade_.running()) { a = true; invalidate(); }
        if (sel_x_.running() || sel_y_.running()) { a = true; invalidate(Rect{0, top_, float(w_), float(h_) - top_}); }
        return a;
    }

    void paint(Canvas &c, const Rect &dirty) override {
        kit::Prof prof_("paint-allapps");
        const float W = float(w_), H = float(h_);
        // AA-21: rgba(15,19,24,0.97) and a vertical vignette: black 25 % -> clear (middle) -> black 35 %
        c.fill_src(dirty, Color::rgb(0x0F1318, .97f));
        const int bands = 48;
        for (int i = 0; i < bands; i++) {
            float y0 = H * i / bands, y1 = H * (i + 1) / bands;
            if (y1 < dirty.y || y0 > dirty.y + dirty.h) continue;
            float t = (i + .5f) / bands;
            float a = t < .5f ? .25f * (1 - t * 2) : .35f * (t * 2 - 1);
            if (a > .002f) c.fill(Rect{dirty.x, y0, dirty.w, y1 - y0 + .5f}, Color::black(a));
        }
        float k = fade_.value();
        // search pill (AA-23)
        Rect pr = pill();
        c.round(pr.inset(1), 15, Color::white(.08f * k));   // Qt draws the fill inside the border, not under it
        c.border(pr, 16, 1, Color::white(.06f * k));
        if (field_.empty()) {
            float w = 13 + 6 + ph_.width(), x = pr.x + (pr.w - w) / 2, cy = pr.y + pr.h / 2;
            kit::glyph(c, "search", x + 6.5f, cy, 13, kit::pal().text3.with_alpha(k));
            kit::text_mid(c, ph_, x + 13 + 6, cy, kit::pal().text3.with_alpha(k));
        } else {
            field_.focused = true;
            field_.paint(c, Rect{pr.x + 16, pr.y, pr.w - 32, pr.h}, dirty, Color::white(k), Color::white(.5f * k),
                         kit::pal().accentSoft, nullptr, true);
        }
        if (shown_.empty()) {
            kit::text_mid(c, empty_, (W - empty_.width()) / 2, H * 160 / 1080 + 40, Color::white(.7f * k));
            return;
        }
        kit::ClipScope clip(c, Rect{0, top_, W, H - top_ - 40}, dirty);
        if (clip.empty()) return;
        if (sel_ >= 0) {
            Rect s{sel_x_.value(), sel_y_.value() - scroll_, kTile, kTile};
            c.round(s, theme::T::rMd, Color::white(.10f * k));
            c.border(s, theme::T::rMd, 2, kit::pal().accent.with_alpha(k));
        }
        for (int i = 0; i < int(shown_.size()); i++) {
            Rect cell = cell_rect(i);
            cell.y -= scroll_;
            if (cell.y > dirty.y + dirty.h || cell.y + cell.h < dirty.y) continue;
            if (cell.y > H) break;
            Item &it = all_[size_t(shown_[size_t(i)])];
            if (i == hover_ && i != sel_) c.round(Rect{cell.x + (kCellW - kTile) / 2, cell.y, kTile, kTile}, theme::T::rMd, Color::white(.07f * k));
            kit::icon(c, it.app->icon, cell.x + kCellW / 2, cell.y + 10 + 30, 60, k);
            if (!it.laid) { it.laid = true; kit::set_text(it.label, it.app->name, theme::T::fsSmall, Weight::Normal, scale(), 136); }
            c.text(it.label, cell.x + (kCellW - it.label.width()) / 2, cell.y + 10 + 60 + 10 + it.label.ascent(), Color::white(k));
        }
    }

    void key(const KeyEvent &e) override {
        if (!e.pressed) return;
        int n = int(shown_.size());
        switch (e.sym) {
        case XKB_KEY_Escape:
            // AA-30: the first Esc clears the search, the second closes
            if (!field_.empty()) field_.clear(); else close();
            return;
        case XKB_KEY_Return: case XKB_KEY_KP_Enter:
            if (n) launch(sel_ >= 0 ? sel_ : 0);   // AA-28: the selected app, else the first match
            return;
        case XKB_KEY_Down:
            if (!n) return;
            if (sel_ < 0) select(0); else if (sel_ + cols_ < n) select(sel_ + cols_);
            return;
        case XKB_KEY_Up:
            if (sel_ < 0) return;
            if (sel_ < cols_) { select(-1); return; }   // back to the text
            select(sel_ - cols_);
            return;
        case XKB_KEY_Left: if (sel_ > 0) select(sel_ - 1); return;
        case XKB_KEY_Right: if (sel_ >= 0 && sel_ + 1 < n) select(sel_ + 1); return;
        default: break;
        }
        if (field_.key(e)) { if (sel_ >= 0) select(-1); return; }   // typing drops the selection
    }

    void pointer_motion(float x, float y) override {
        int h = hit(x, y);
        if (h != hover_) { int o = hover_; hover_ = h; inval_cell(o); inval_cell(h); }
    }
    void pointer_leave() override { int o = hover_; hover_ = -1; inval_cell(o); }
    void pointer_button(uint32_t b, bool pressed, float x, float y) override {
        if (b != 0x110 || pressed) return;
        int i = hit(x, y);
        if (i >= 0) launch(i);
        else if (!pill().contains(x, y)) close();   // AA-30: a click on empty space closes
    }
    void pointer_axis(float, float dy) override {
        float o = scroll_;
        scroll_ = std::clamp(scroll_ + dy * 2.5f, 0.f, max_scroll());
        if (scroll_ != o) invalidate();
    }

private:
    struct Item { const apps::App *app; TextLayout label; bool laid = false; };
    std::vector<Item> all_;
    std::vector<int> shown_;
    TextField field_;
    TextLayout ph_, empty_;
    kit::Tween fade_, sel_x_, sel_y_;
    uint32_t gen_ = 0;
    int cols_ = 3, sel_ = -1, hover_ = -1, conn_ = 0;
    float top_ = 0, x0_ = 0, scroll_ = 0;

    Rect pill() const { return Rect{(float(w_) - 281) / 2, float(h_) * 73 / 1080, 281, 32}; }
    void layout() {
        cols_ = std::clamp(int(std::floor((float(w_) - 40) / kCellW)), 3, 7);
        x0_ = (float(w_) - cols_ * kCellW) / 2;
        top_ = float(h_) * 160 / 1080 - 10;
    }
    Rect cell_rect(int i) const { return Rect{x0_ + (i % cols_) * kCellW, top_ + (i / cols_) * kCellH, kCellW, kCellH}; }
    float max_scroll() const {
        int rows = (int(shown_.size()) + cols_ - 1) / cols_;
        return std::max(0.f, rows * kCellH - (float(h_) - top_ - 40));
    }
    int hit(float x, float y) const {
        if (y < top_ || y > float(h_) - 40) return -1;
        for (int i = 0; i < int(shown_.size()); i++) {
            Rect c = cell_rect(i);
            c.y -= scroll_;
            if (c.inset(18).contains(x, y)) return i;   // AA-26: click area inset 18
        }
        return -1;
    }
    void inval_cell(int i) { if (i >= 0) { Rect c = cell_rect(i); c.y -= scroll_; invalidate(c); } }

    void build() {
        gen_ = apps::generation();
        all_.clear();
        for (auto &a : apps::all()) all_.push_back({&a, {}, false});
        // AA-27: by name, Korean collation, no letter groups
        std::stable_sort(all_.begin(), all_.end(), [](const Item &a, const Item &b) { return apps::less_ko(a.app->name, b.app->name); });
        filter();
    }
    void filter() {
        // AA-24: case-insensitive substring of the name, the composing syllable included
        std::string q = kit::fold(field_.display());
        shown_.clear();
        for (int i = 0; i < int(all_.size()); i++)
            if (q.empty() || all_[size_t(i)].app->k_name.find(q) != std::string::npos) shown_.push_back(i);
        scroll_ = 0;
        hover_ = -1;
        sel_ = -1;
    }
    void select(int i) {
        const auto &t = theme::get();
        if (i < 0) { sel_ = -1; invalidate(); return; }
        Rect c = cell_rect(i);
        float x = c.x + (kCellW - kTile) / 2, y = c.y;
        if (sel_ < 0 || t.motion <= 0) { sel_x_.set(x); sel_y_.set(y); }
        else { sel_x_.go(x, t.ms(theme::T::slideMs)); sel_y_.go(y, t.ms(theme::T::slideMs)); }
        sel_ = i;
        float view = float(h_) - top_ - 40;
        if (c.y - top_ < scroll_) scroll_ = c.y - top_;
        else if (c.y - top_ + kCellH > scroll_ + view) scroll_ = c.y - top_ + kCellH - view;
        invalidate();
    }
    void launch(int i) {
        if (i < 0 || i >= int(shown_.size())) return;
        const apps::App *a = all_[size_t(shown_[size_t(i)])].app;
        close();
        apps::launch(*a);
    }
};
} // namespace
DS_POPUP("allapps", AllApps);
} // namespace ds
