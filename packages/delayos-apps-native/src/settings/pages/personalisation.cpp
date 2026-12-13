// 하는 일: 설정 › 개인 설정 첫 화면이에요. 미리 보기, 라이트/다크/자동 모드, 독/작업 표시줄 모양, 독 자동 숨기기, 모든 앱 보기 모양, 애니메이션, 배경·색·글꼴·포인터로 가는 줄.
// 부르는 곳: app.cpp 가 registry id "personalisation" 으로 만들어요. 뒷단: sb/appearance.cpp. Port of Personalisation.qml.
#include "../s6appear.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace ds::settings::s6;

class PersonalisationPage : public Page {
public:
    Look look;
    PreviewThumb *prev = nullptr;
    ModeTile *tiles[3] = {};
    LayoutCard *cards[3] = {};
    SettingsRow *r_bg, *r_col, *r_auto, *r_apps, *r_motion;
    Toggle *autotg;
    PickDropdown *appsdd, *motiondd;
    bool loading = false;
    static constexpr const char *kModes[3] = {"light", "dark", "auto"};
    static constexpr const char *kLayouts[3] = {"split", "taskbar", "dock"};
    static constexpr const char *kStyles[2] = {"list", "grid"};
    static constexpr const char *kLevels[3] = {"on", "fast", "off"};

    void build(Box *b) override {
        b->add<Spacer>(23, 0);
        auto *flow = b->add<Flow>(30, 16);
        prev = flow->add<PreviewThumb>(220, 134);
        auto *col = flow->add<Box>(Box::Column, 12);
        col->pad[0] = 6;
        auto *hd = col->add<Label>(tr("적용할 모드 선택"), 13, Weight::SemiBold);
        (void)hd;
        auto *row = col->add<Box>(Box::Row, 8);
        const char *names[3] = {"라이트", "다크", "자동(일몰)"};
        for (int i = 0; i < 3; i++) {
            tiles[i] = row->add<ModeTile>(kModes[i], tr(names[i]));
            tiles[i]->clicked = [this, i] { set_mode(kModes[i]); };
        }
        b->add<Spacer>(40, 0);

        r_bg = mkrow(b, tr("배경"), "", "insert-image");
        r_bg->chevron = true;
        r_bg->clicked = [this] { ctx->navigate("background"); };
        r_col = mkrow(b, tr("색"), "", "preferences-desktop-color");
        r_col->chevron = true;
        r_col->clicked = [this] { ctx->navigate("colours"); };

        key(b->add<SectionHeader>(tr("독 및 작업 표시줄")), "dock");
        auto *cr = b->add<Box>(Box::Row, 10);
        cr->pad[3] = 6;
        const char *lnames[3] = {"독", "작업 표시줄", "독 및 상단 바"};
        for (int i = 0; i < 3; i++) {
            cards[i] = cr->add<LayoutCard>(tr(lnames[i]), i == 1, i == 0);
            cards[i]->clicked = [this, i] { set_layout(kLayouts[i]); };
        }
        r_auto = key(mkrow(b, tr("독 자동 숨기기"), "", "view-fullscreen"), "autohide");
        autotg = tog_row(r_auto, false, guard([this](bool on) {
            if (loading) return;
            look.st.set("autohide", Json(on));
            ctx->call("appearance.set_autohide", Json::arr({on}), guard([this](const Json &r) {
                if (!(r["ok"].type() == Json::Bool && r["ok"].b())) ctx->toast(tr("독 자동 숨기기를 바꾸지 못했습니다"), "g:cross");
                load();
            }));
        }));
        key(b->add<SectionHeader>(tr("시작")), "start");
        r_apps = key(mkrow(b, tr("모든 앱 보기"), tr("시작 메뉴에서 모든 앱을 누르면 나오는 모양"), "view-list-icons"), "allapps");
        appsdd = dd_row(r_apps, {tr("시작 메뉴 안의 목록"), tr("전체 화면 그리드")}, 0, guard([this](int i) {
            if (loading || i < 0 || i > 1) return;
            look.st.set("allapps", Json(std::string(kStyles[i])));
            ctx->call("appearance.set_allapps", Json::arr({std::string(kStyles[i])}));
        }), 190);
        b->add<SectionHeader>(tr("시각 효과"));
        r_motion = key(mkrow(b, tr("애니메이션 효과"), tr("창을 열고 닫거나 최소화·최대화할 때의 움직임"), "preferences-desktop-effects"), "motion");
        motiondd = dd_row(r_motion, {tr("켬"), tr("빠르게"), tr("끔")}, 0, guard([this](int i) {
            if (loading || i < 0 || i > 2) return;
            look.st.set("motion", Json(std::string(kLevels[i])));
            ctx->call("appearance.set_motion", Json::arr({std::string(kLevels[i])}));
        }), 130);
        b->add<SectionHeader>(tr("관련 설정"));
        auto *f = mkrow(b, tr("글꼴"), tr("글꼴 및 크기"), "g:font");
        f->chevron = true;
        f->clicked = [this] { ctx->navigate("fonts"); };
        auto *p = mkrow(b, tr("마우스 포인터"), tr("포인터 모양 및 크기"), "g:cursor");
        p->chevron = true;
        p->clicked = [this] { ctx->navigate("cursors"); };
    }
    void shown() override { load(); }
    void hidden() override { wall_cache_trim(); }
    void load() { load_look(this, &look, [this] { fill(); }); }
    void fill() {
        loading = true;
        Json cur = look.cur();
        bool dark = theme::get().dark;
        prev->wallpaper = Look::thumb(cur, dark);
        prev->dark = dark;
        prev->taskbar = look.taskbar();
        prev->update();
        std::string mode = look.st["mode"].str();
        for (int i = 0; i < 3; i++) {
            tiles[i]->selected = mode == kModes[i];
            tiles[i]->wall_day = Look::thumb(cur, false);
            tiles[i]->wall_night = Look::thumb(cur, true);
            tiles[i]->accent = theme::get().accent;
            tiles[i]->taskbar = look.taskbar();
            tiles[i]->update();
        }
        std::string name = cur.is_null() ? "DelayOS Tide" : cur["name"].str();
        r_bg->set_subtitle(cur["own"].truthy() ? tr("내 사진: ") + name : tr("DelayOS 배경 화면: ") + name);
        std::string an = look.st["accentName"].str();
        r_col->set_subtitle(look.mode_label() + tr(" 모드, ") + tr(an) + tr(" 강조색"));
        std::string lay = look.st["layout"].str();
        for (int i = 0; i < 3; i++) { cards[i]->selected = lay == kLayouts[i]; cards[i]->update(); }
        bool tb = look.taskbar();
        r_auto->set_enabled(!tb);
        r_auto->set_subtitle(tb ? tr("독 모양에서만 사용할 수 있습니다") : tr("화면 아래쪽을 가리키면 다시 나타납니다"));
        autotg->set_checked(look.st["autohide"].truthy(), false);
        std::string st = look.st["allapps"].truthy() ? look.st["allapps"].str() : "list";
        appsdd->set_current(st == "grid" ? 1 : 0);
        std::string lv = look.st["motion"].truthy() ? look.st["motion"].str() : "on";
        motiondd->set_current(lv == "fast" ? 1 : lv == "off" ? 2 : 0);
        loading = false;
    }
    void set_mode(const std::string &m) {
        look.st.set("mode", Json(m));
        apply_mode_now(m);
        fill();
        ctx->call("appearance.set_mode", Json::arr({m}));
    }
    void set_layout(const std::string &l) {
        std::string old = look.st["layout"].str();
        look.st.set("layout", Json(l));
        fill();
        // not applied: the card the shell really has is shown again
        ctx->call("appearance.set_layout", Json::arr({l}), guard([this, old](const Json &r) {
            if (r["ok"].type() == Json::Bool && !r["ok"].b()) {
                ctx->toast(tr("레이아웃 도구를 찾지 못했습니다"), "g:cross");
                look.st.set("layout", Json(old));
                fill();
            }
        }));
    }
};
} // namespace
DS_SETTINGS_PAGE("personalisation", PersonalisationPage);
} // namespace ds::settings
