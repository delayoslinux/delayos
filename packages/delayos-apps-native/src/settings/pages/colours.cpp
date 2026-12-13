// 하는 일: 설정 › 개인 설정 › 색 페이지예요. 라이트/다크/자동 모드와 11가지 강조색 고르기(미리 보기 포함), 배경·야간 모드로 가는 줄.
// 부르는 곳: app.cpp 가 registry id "colours" 로 만들어요. 뒷단: sb/appearance.cpp (set_mode, set_accent). Port of Colours.qml.
#include "../s6appear.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace ds::settings::s6;

// the little square of the current / hovered accent colour in the card header
class Swatch : public Widget {
public:
    Color color;
    Swatch() { fixed_w = fixed_h = 20; }
    void paint(Canvas &c, const Rect &) override { c.round(rect, theme::T::rXs, color); }
};

static std::string upper_s(std::string s) { for (auto &c : s) c = char(toupper((unsigned char)c)); return s; }
class ColoursPage : public Page {
public:
    Look look;
    int hover = -1;
    SettingsRow *r_mode = nullptr;
    PickDropdown *modedd = nullptr;
    Expander *ex = nullptr;
    Swatch *sw = nullptr;
    AccentGrid *grid = nullptr;
    Label *cap = nullptr;
    PreviewThumb *prev = nullptr;
    bool loading = false;
    static constexpr const char *kModes[3] = {"light", "dark", "auto"};

    int cur_idx() const {
        std::string a = upper_s(look.st["accent"].str());
        for (int i = 0; i < kAccentCount; i++) {
            char b[8];
            snprintf(b, sizeof b, "#%06X", kAccents[i].rgb);
            if (a == b) return i;
        }
        std::string n = look.st["accentName"].str();
        for (int i = 0; i < kAccentCount; i++) if (n == kAccents[i].name) return i;
        return 0;
    }
    void build(Box *b) override {
        r_mode = key(mkrow(b, tr("모드 선택"), tr("DelayOS와 앱의 색을 바꿉니다"), "g:contrast"), "mode");
        modedd = dd_row(r_mode, {tr("라이트"), tr("다크"), tr("자동(일몰)")}, 1, guard([this](int i) {
            if (loading || i < 0 || i > 2) return;
            look.st.set("mode", Json(std::string(kModes[i])));
            apply_mode_now(kModes[i]);
            fill();
            ctx->call("appearance.set_mode", Json::arr({std::string(kModes[i])}));
        }), 190);
        ex = key(b->add<Expander>(tr("강조색"), "", "preferences-desktop-color", true), "accent");
        sw = new Swatch;
        ex->head->set_control(sw);
        auto *row = ex->body->add<Box>(Box::Row, 24);
        row->pad[3] = 40;
        auto *left = row->add<Box>(Box::Column, 12);
        left->add<Label>(tr("DelayOS 색"), 13);
        grid = left->add<AccentGrid>();
        grid->hover_changed = [this](int i) { hover = i; fill_caption(); };
        grid->picked = [this](int i) { hover = -1; apply(i); };
        cap = left->add<Label>("", 12);
        cap->tone = Tone::Secondary;
        row->add<Spacer>(0, 0)->stretch = 1;
        auto *right = row->add<Box>(Box::Column, 12);
        right->add<Label>(tr("미리 보기"), 13);
        prev = right->add<PreviewThumb>(220, 134);
        prev->has_accent = true;

        b->add<SectionHeader>(tr("관련 설정"));
        auto *bg = mkrow(b, tr("배경"), tr("바탕 화면 배경 화면"), "insert-image");
        bg->chevron = true;
        bg->clicked = [this] { ctx->navigate("background"); };
        auto *nm = mkrow(b, tr("야간 모드"), tr("저녁에 화면 색을 따뜻하게"), "g:moon");
        nm->chevron = true;
        nm->clicked = [this] { ctx->navigate("display", "d-night"); };
    }
    void shown() override { load(); }
    void hidden() override { wall_cache_trim(); }
    void load() { load_look(this, &look, [this] { fill(); }); }
    void fill_caption() {
        int ci = cur_idx();
        if (hover >= 0 && hover != ci) cap->set_text(tr(kAccents[hover].name) + tr(". 클릭하면 사용합니다."));
        else cap->set_text(tr(kAccents[ci].name) + tr(" (현재)"));
        sw->color = Color::rgb(kAccents[hover >= 0 ? hover : ci].rgb);
        sw->update();
        prev->accent = sw->color;
        prev->update();
    }
    void fill() {
        loading = true;
        std::string m = look.st["mode"].str();
        modedd->set_current(m == "light" ? 0 : m == "auto" ? 2 : 1);
        int ci = cur_idx();
        ex->head->set_subtitle(tr(kAccents[ci].name) + tr(". 버튼, 스위치, 선택 및 포커스에 사용됩니다."));
        grid->current = ci;
        grid->update();
        Json cur = look.cur();
        prev->wallpaper = Look::thumb(cur, theme::get().dark);
        prev->dark = theme::get().dark;
        prev->taskbar = look.taskbar();
        fill_caption();
        loading = false;
    }
    // the colour changes on screen first, then the backend saves it
    void apply(int i) {
        char hex[8];
        snprintf(hex, sizeof hex, "#%06X", kAccents[i].rgb);
        look.st.set("accent", Json(std::string(hex)));
        look.st.set("accentName", Json(std::string(kAccents[i].name)));
        apply_accent_now(Color::rgb(kAccents[i].rgb));
        fill();
        ctx->call("appearance.set_accent", Json::arr({std::string(hex), std::string(kAccents[i].name)}));
    }
};
} // namespace
DS_SETTINGS_PAGE("colours", ColoursPage);
} // namespace ds::settings
