// 하는 일: 마우스 및 터치패드 페이지예요. 기본 버튼, 포인터 속도, 게이밍(원시 입력), 스크롤, 터치패드 탭·스크롤·입력 중 끄기.
// 부르는 곳: app.cpp 가 registry id "mouse" 로 만들어요. 뒷단: sb/inputdev.cpp (libinput D-Bus + kcminputrc).
// Port of qml/pages/Mouse.qml.
#include "../s5util.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace s5;

// KWin 값(가속 -1~1, 스크롤 0.2~3)과 슬라이더 값(0~1)을 서로 바꾸는 계산
float a2s(double a) { return float((a + 1) / 2); }
double s2a(float s) { return s * 2.0 - 1.0; }
float f2s(double f) { return float(std::max(0.0, std::min(1.0, (f - 0.2) / 2.8))); }
double s2f(float s) { return 0.2 + s * 2.8; }

class MousePage : public Page {
public:
    Json st;
    bool ready = false;
    struct Ctl { SettingsRow *row; enum K { Toggle_, Slider_, Drop_ } k; Toggle *t = nullptr; Slider *s = nullptr; Dropdown *d = nullptr;
                 const char *dev, *field; bool tp; };
    std::vector<Ctl> ctls;
    Label *no_tp = nullptr;
    SettingsRow *r_primary = nullptr, *r_flat = nullptr, *r_middle = nullptr, *r_dwt = nullptr;
    Toggle *flat_sw = nullptr, *middle_sw = nullptr, *natural_sw = nullptr, *tap_sw = nullptr, *dwt_sw = nullptr;
    Slider *speed = nullptr, *scroll = nullptr, *t_speed = nullptr, *t_scroll = nullptr;
    Dropdown *primary = nullptr, *t_natural = nullptr;
    std::vector<SettingsRow *> mouse_rows, tp_rows;

    void set(bool tp, const char *prop, Json v) { ctx->call("inputdev.set_prop", Json::arr({tp, prop, v})); }

    SettingsRow *slider_row(Box *b, const char *k, const std::string &title, const std::string &sub, const std::string &icon, Slider *&out,
                            std::function<void(float)> committed) {
        SettingsRow *r = row(b, title, sub, icon);
        key(r, k);
        out = new Slider(0, 1, 0.5f);
        out->fixed_w = 284;
        out->released = std::move(committed);
        r->set_control(out);
        return r;
    }

    void build(Box *b) override {
        b->add<SectionHeader>(tr("마우스"));
        primary = dropdown_row(b, tr("기본 마우스 버튼"), tr("선택하고 여는 데 쓰는 버튼"), "input-mouse", {tr("왼쪽"), tr("오른쪽")}, 0,
                               [this](int i) { set(false, "leftHanded", i == 1); }, 0, &r_primary);
        key(r_primary, "m-primary");
        mouse_rows.push_back(r_primary);
        mouse_rows.push_back(slider_row(b, "m-speed", tr("마우스 포인터 속도"), "", "edit-select", speed, [this](float v) { set(false, "pointerAcceleration", s2a(v)); }));
        // flat acceleration profile (libinput): the pointer moves exactly as far as the mouse does, like raw input in games
        flat_sw = toggle_row(b, tr("게이밍 (원시 입력)"), tr("포인터 가속을 끄고 마우스를 움직인 만큼만 커서가 움직입니다"), "g:gamepad", [this](Toggle *, bool on) {
            ctx->call("inputdev.set_flat", Json::arr({on}), guard([this](const Json &) {
                ctx->call("inputdev.state", Json::arr(), guard([this](const Json &s) { if (!s.has("error")) { st = s; fill(); } }));
            }));
        }, &r_flat);
        key(r_flat, "m-flat");
        mouse_rows.push_back(slider_row(b, "m-scroll", tr("스크롤 속도"), tr("마우스 휠을 한 번 돌릴 때 움직이는 거리"), "transform-move-vertical", scroll,
                                        [this](float v) { set(false, "scrollFactor", s2f(v)); }));
        SettingsRow *rn = nullptr;
        natural_sw = toggle_row(b, tr("스크롤 방향 반대로"), tr("터치패드처럼 휠을 돌리는 방향으로 페이지가 움직입니다"), "g:swap",
                                [this](Toggle *, bool on) { set(false, "naturalScroll", on); }, &rn);
        key(rn, "m-natural");
        mouse_rows.push_back(rn);
        middle_sw = toggle_row(b, tr("가운데 클릭 에뮬레이션"), tr("왼쪽과 오른쪽 버튼을 함께 누르면 가운데 클릭이 됩니다"), "input-mouse",
                               [this](Toggle *, bool on) { set(false, "middleEmulation", on); }, &r_middle);
        key(r_middle, "m-middle");

        b->add<SectionHeader>(tr("터치패드"));
        no_tp = sub_text(b, tr("이 PC에서 터치패드를 찾지 못했습니다."));
        no_tp->set_visible(false);
        SettingsRow *rt = nullptr;
        tap_sw = toggle_row(b, tr("탭하여 클릭"), tr("한 손가락으로 탭하면 클릭, 두 손가락으로 탭하면 오른쪽 클릭"), "input-touchpad",
                            [this](Toggle *, bool on) { set(true, "tapToClick", on); }, &rt);
        key(rt, "t-tap");
        tp_rows.push_back(rt);
        tp_rows.push_back(slider_row(b, "t-speed", tr("커서 속도"), "", "edit-select", t_speed, [this](float v) { set(true, "pointerAcceleration", s2a(v)); }));
        SettingsRow *rtn = nullptr;
        t_natural = dropdown_row(b, tr("스크롤 방향"), tr("두 손가락으로 스크롤"), "transform-move-vertical",
                                 {tr("아래로 움직이면 아래로 스크롤"), tr("아래로 움직이면 위로 스크롤")}, 0,
                                 [this](int i) { set(true, "naturalScroll", i == 1); }, 236, &rtn);
        key(rtn, "t-natural");
        tp_rows.push_back(rtn);
        tp_rows.push_back(slider_row(b, "t-scroll", tr("스크롤 속도"), "", "transform-move-vertical", t_scroll, [this](float v) { set(true, "scrollFactor", s2f(v)); }));
        dwt_sw = toggle_row(b, tr("입력하는 동안 터치패드 끄기"), tr("타자를 칠 때 손바닥이 닿아 커서가 움직이지 않게 합니다"), "input-keyboard",
                            [this](Toggle *, bool on) { set(true, "disableWhileTyping", on); }, &r_dwt);
        key(r_dwt, "t-dwt");

        b->add<SectionHeader>(tr("관련 설정"));
        auto *km = row(b, tr("키 매핑"), tr("키보드와 마우스로 Android 게임 플레이"), "input-keyboard");
        km->chevron = true;
        km->clicked = [this] { ctx->navigate("keymapping"); };
        // every libinput option of KDE's mouse window is on this page; the pointer look is the cursors page
        auto *cu = row(b, tr("마우스 포인터 모양"), tr("포인터 모양 및 크기"), "g:cursor");
        cu->chevron = true;
        cu->clicked = [this] { ctx->navigate("cursors"); };
    }

    void shown() override {
        ctx->call("inputdev.state", Json::arr(), guard([this](const Json &r) {
            if (!r.has("error")) { st = r; }
            ready = true;
            fill();
        }));
    }

    void fill() {
        bool hm = st["hasMouse"].b(true), ht = st["hasTouchpad"].b();
        const Json &m = st["mouse"], &t = st["touchpad"];
        for (auto *r : mouse_rows) r->set_enabled(hm);
        primary->set_current(m["leftHanded"].b() ? 1 : 0);
        speed->set_value(m.is_obj() ? a2s(m["accel"].d()) : 0.5f);
        flat_sw->set_checked(m["flat"].b(), false);
        r_flat->set_enabled(hm && m["flatSupported"].b());
        scroll->set_value(m.is_obj() ? f2s(m["scroll"].d()) : 0.29f);
        natural_sw->set_checked(m["natural"].b(), false);
        middle_sw->set_checked(m["middle"].b(), false);
        r_middle->set_enabled(hm && m["middleSupported"].b());
        no_tp->set_visible(ready && !ht);
        for (auto *r : tp_rows) r->set_enabled(ht);
        tap_sw->set_checked(t.is_obj() ? t["tap"].b() : true, false);
        t_speed->set_value(t.is_obj() ? a2s(t["accel"].d()) : 0.5f);
        t_natural->set_current(t["natural"].b() ? 1 : 0);
        t_scroll->set_value(t.is_obj() ? f2s(t["scroll"].d()) : 0.29f);
        dwt_sw->set_checked(t.is_obj() ? t["dwt"].b() : true, false);
        r_dwt->set_enabled(ht && t["dwtSupported"].b());
    }
};
} // namespace
DS_SETTINGS_PAGE("mouse", MousePage);
} // namespace ds::settings
