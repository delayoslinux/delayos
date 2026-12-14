// 하는 일: 설정 › 시스템 › 디스플레이 페이지예요. 밝기, 야간 모드, 배율, 해상도, 방향, 여러 화면(주 화면 · 켜기 · 위치),
//          주사율, VRR, HDR, 넓은 색 영역. 해상도 · 주사율을 바꾸면 15초 '유지할까요?' 창이 떠요 (답이 없으면 되돌려요).
// 부르는 곳: app.cpp 가 registry id "display" 로 만들어요. 뒷단: sb/display.cpp (kscreen-doctor).
// Port of qml/pages/Display.qml.
#include "../s5util.h"
#include "core/loop.h"
#include <cmath>
#include <memory>

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace s5;

// the monitor picker card (QML: 130 × 72, number over name, accent when picked)
class ScreenCard : public Widget {
public:
    std::function<void()> clicked;
    bool picked = false;
    ScreenCard(int n, std::string name) { num_.str = std::to_string(n); num_.size = 22; num_.weight = Weight::SemiBold; name_.str = std::move(name); name_.size = 12; }
    bool focusable() const override { return true; }
    uint32_t cursor_shape() const override { return 9; }
    Size measure(float) override { return {130, 72}; }
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { return b == 0x110; }
    void on_click(float, float, int b) override { if (b == 0x110 && clicked) clicked(); }
    bool on_key(const KeyEvent &e) override {
        if (e.pressed && (e.sym == XKB_KEY_Return || e.sym == XKB_KEY_space || e.sym == XKB_KEY_KP_Enter)) { if (clicked) clicked(); return true; }
        return false;
    }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = theme::get();
        c.round(rect, theme::T::rMd, picked ? t.accentSoft() : (hovered() ? t.hoverSoft() : t.card()));
        if (picked) c.border(rect, theme::T::rMd, 1.5f, t.accentBorder());
        const TextLayout &a = num_.at(c.scale()), &b = name_.at(c.scale());
        float h = a.height() + 2 + b.height(), y = rect.y + std::round((rect.h - h) / 2);
        c.text(a, rect.x + std::round((rect.w - a.width()) / 2), y + a.ascent(), t.text1());
        c.text(b, rect.x + std::round((rect.w - b.width()) / 2), y + a.height() + 2 + b.ascent(), t.text2());
        if (focus_visible()) c.border(rect.inset(-3), theme::T::rMd + 3, 2, t.accent);
    }
private:
    Text num_, name_;
};

const float kScales[] = {1, 1.25f, 1.5f, 1.75f, 2};
const char *kRots[] = {"normal", "left", "inverted", "right"};
const char *kSides[] = {"left", "right", "above", "below"};

class DisplayPage : public Page {
public:
    Json outs = Json::arr(), night = Json::obj({{"active", false}, {"temp", 4500}}), bright = Json::obj({{"available", false}, {"value", 1}});
    int sel = 0;
    std::vector<float> scale_list;
    Box *picker = nullptr;
    Box *screen_head = nullptr;   // holds the "화면 1 · name" header (SectionHeader has no set_text)
    SectionHeader *multi_head = nullptr;
    SettingsRow *bright_row = nullptr, *night_str_row = nullptr, *prim_row = nullptr, *use_row = nullptr, *side_row = nullptr,
                *vrr_row = nullptr, *hdr_row = nullptr, *wcg_row = nullptr;
    Slider *bright_sl = nullptr, *night_sl = nullptr;
    Toggle *night_tg = nullptr, *prim_tg = nullptr, *use_tg = nullptr, *hdr_tg = nullptr, *wcg_tg = nullptr;
    Dropdown *scale_dd = nullptr, *mode_dd = nullptr, *rot_dd = nullptr, *side_dd = nullptr, *rate_dd = nullptr, *vrr_dd = nullptr;
    bool bright_busy = false, has_next = false;
    float bright_next = 0;
    // "keep these settings?"
    Json keep;
    std::string keep_out;
    int keep_left = 0, keep_timer = -1;
    Dialog *keep_dlg = nullptr;
    Label *keep_text = nullptr;

    ~DisplayPage() override { if (keep_timer >= 0) Loop::get().cancel(keep_timer); }

    const Json &o() const { return outs[size_t(sel)]; }
    bool have_o() const { return size_t(sel) < outs.size(); }

    void build(Box *b) override {
        picker = b->add<Box>(Box::Row, 10);
        picker->pad[2] = 6;
        screen_head = b->add<Box>(Box::Column, 0);
        bright_row = row(b, tr("밝기"), tr("기본 제공 디스플레이의 밝기"), "g:sun");
        key(bright_row, "d-bright");
        bright_sl = new Slider(0, 1, 1);
        bright_sl->changed = [this](float v) { set_bright(v); };
        bright_sl->released = [this](float v) { bright.set("value", double(v)); set_bright(v); };
        bright_row->set_control(bright_sl);
        SettingsRow *nr = nullptr;
        night_tg = toggle_row(b, tr("야간 모드"), tr("저녁에 화면 색을 따뜻하게 만들어 잠들기 쉽게 합니다"), "g:moon", [this](Toggle *, bool on) {
            night.set("active", on);
            night_str_row->set_visible(on);
            ctx->call("display.set_nightlight", Json::arr({on}), guard([this](const Json &) { load_night(); }));
        }, &nr);
        key(nr, "d-night");
        night_str_row = row(b, tr("야간 모드 강도"), "", "g:sun");
        night_sl = new Slider(6500, 2500, 4500);
        night_sl->released = [this](float v) {
            long long t = std::lround(v);
            night.set("temp", t);
            ctx->call("display.set_nightlight", Json::arr({true, t}), [](const Json &) {});
        };
        night_str_row->set_control(night_sl);
        night_str_row->set_visible(false);

        b->add<SectionHeader>(tr("배율 및 레이아웃"));
        SettingsRow *r = nullptr;
        scale_dd = dropdown_row(b, tr("배율"), tr("텍스트, 앱 및 기타 항목의 크기"), "zoom-in", {""}, 0, [this](int i) {
            if (!have_o() || size_t(i) >= scale_list.size()) return;
            double s = std::round(scale_list[size_t(i)] * 100) / 100;
            apply("display.set_scale", Json::arr({o()["name"].s(), s}), tr("배율을 바꾸지 못했습니다"));
        }, 200, &r);
        key(r, "d-scale");
        mode_dd = dropdown_row(b, tr("디스플레이 해상도"), tr("연결된 디스플레이에 맞게 해상도 조정"), "g:monitor", {""}, 0, [this](int i) {
            if (!have_o()) return;
            const Json &m = o()["modes"][size_t(i)];
            apply("display.set_mode", Json::arr({o()["name"].s(), m["w"].i(), m["h"].i(), o()["current"]["r"].d(0)}), tr("해상도를 바꾸지 못했습니다"));
        }, 230, &r);
        key(r, "d-res");
        rot_dd = dropdown_row(b, tr("디스플레이 방향"), "", "object-rotate-right",
                              {tr("가로"), tr("세로"), tr("가로(대칭 이동)"), tr("세로(대칭 이동)")}, 0, [this](int i) {
            if (have_o()) apply("display.set_rotation", Json::arr({o()["name"].s(), kRots[i]}), tr("방향을 바꾸지 못했습니다"));
        }, 0, &r);
        key(r, "d-rot");

        multi_head = b->add<SectionHeader>(tr("여러 디스플레이"));
        prim_tg = toggle_row(b, tr("주 디스플레이로 사용"), tr("작업 표시줄, 새 창과 전체 화면 게임이 이 디스플레이에 나타납니다"), "g:monitor",
                             [this](Toggle *, bool on) { toggle("display.set_primary", on, tr("주 디스플레이를 바꾸지 못했습니다")); }, &prim_row);
        key(prim_row, "d-primary");
        use_tg = toggle_row(b, tr("이 디스플레이 사용"), tr("끄면 이 디스플레이에 아무것도 표시하지 않습니다"), "g:monitor",
                            [this](Toggle *, bool on) { toggle("display.set_enabled", on, tr("켜져 있는 마지막 디스플레이는 끌 수 없습니다")); }, &use_row);
        side_dd = dropdown_row(b, tr("위치"), tr("마우스가 이 방향으로 넘어갑니다"), "view-split-left-right",
                               {tr("주 디스플레이의 왼쪽"), tr("주 디스플레이의 오른쪽"), tr("주 디스플레이의 위"), tr("주 디스플레이의 아래")}, 0,
                               [this](int i) { if (have_o()) apply("display.set_position", Json::arr({o()["name"].s(), kSides[i]}), tr("위치를 바꾸지 못했습니다")); },
                               0, &side_row);
        key(side_row, "d-side");

        b->add<SectionHeader>(tr("고급"));
        rate_dd = dropdown_row(b, tr("새로 고침 빈도"), tr("빈도가 높을수록 움직임이 부드럽고 전력을 더 씁니다"), "speedometer", {""}, 0, [this](int i) {
            if (have_o()) apply("display.set_rate", Json::arr({o()["name"].s(), o()["rates"][size_t(i)].i()}), tr("새로 고침 빈도를 바꾸지 못했습니다"));
        }, 0, &r);
        key(r, "d-rate");
        vrr_dd = dropdown_row(b, tr("가변 새로 고침 빈도 (VRR)"), "", "g:gamepad", {tr("사용 안 함"), tr("항상"), tr("전체 화면 앱에서만")}, 0, [this](int i) {
            static const char *p[] = {"never", "always", "automatic"};
            if (have_o()) apply("display.set_vrr", Json::arr({o()["name"].s(), p[i]}), tr("VRR 설정을 바꾸지 못했습니다"));
        }, 0, &vrr_row);
        hdr_tg = toggle_row(b, tr("HDR 사용"), tr("HDR 게임과 동영상을 더 밝고 생생하게 표시합니다"), "g:sun",
                            [this](Toggle *, bool on) { toggle("display.set_hdr", on, tr("HDR 설정을 바꾸지 못했습니다")); }, &hdr_row);
        wcg_tg = toggle_row(b, tr("넓은 색 영역"), tr("모니터가 표시할 수 있는 더 넓은 색 범위를 씁니다"), "g:monitor",
                            [this](Toggle *, bool on) { toggle("display.set_wcg", on, tr("색 영역 설정을 바꾸지 못했습니다")); }, &wcg_row);
        auto *cp = row(b, tr("색 프로필"), tr("모니터 색 보정 파일(ICC) 지정"), "g:monitor");
        cp->chevron = true;
        cp->clicked = [this] { ctx->navigate("colorprofile"); };
        sync();
    }

    void shown() override { load(); }

    // ---- loading
    void load() {
        load_outputs({});
        load_night();
        ctx->call("display.brightness", Json::arr(), guard([this](const Json &r) {
            if (r.is_obj() && !r.has("error")) bright = r;
            sync_bright();
        }));
    }
    void load_night() {
        ctx->call("display.nightlight", Json::arr(), guard([this](const Json &r) {
            if (r.is_obj() && !r.has("error")) night = r;
            night_tg->set_checked(night["active"].truthy(), false);
            night_sl->set_value(float(night["temp"].i(4500)));
            night_str_row->set_visible(night["active"].truthy());
        }));
    }
    void load_outputs(std::function<void()> done) {
        ctx->call("display.outputs", Json::arr(), guard([this, done](const Json &r) {
            if (r["outputs"].is_arr()) outs = r["outputs"];
            if (size_t(sel) >= outs.size()) sel = 0;
            sync();
            if (done) done();
        }));
    }
    void sync_bright() {
        bool av = bright["available"].truthy();
        bright_row->set_subtitle(av ? tr("기본 제공 디스플레이의 밝기") : tr("이 디스플레이는 밝기 조절을 지원하지 않습니다"));
        bright_row->set_enabled(av);
        bright_sl->set_value(float(bright["value"].d(1)));
    }

    // the whole page from `outs` / `sel` (QML bindings)
    void sync() {
        size_t n = outs.size();
        picker->clear();
        picker->set_visible(n > 1);
        for (size_t i = 0; n > 1 && i < n; i++) {
            auto *c = picker->add<ScreenCard>(int(i) + 1, outs[i]["name"].s());
            c->picked = int(i) == sel;
            c->clicked = [this, i] { sel = int(i); sync(); };
        }
        bool h = have_o();
        screen_head->clear();
        screen_head->add<SectionHeader>(h ? tr("화면") + " " + std::to_string(sel + 1) + "\u00A0 \u00B7 " + o()["name"].s() : tr("화면"));
        // scale: the list plus the output's own scale when it is not one of them
        float cur = h ? float(std::round(o()["scale"].d(1) * 100) / 100) : 1;
        scale_list.assign(std::begin(kScales), std::end(kScales));
        bool known = std::any_of(scale_list.begin(), scale_list.end(), [cur](float s) { return std::fabs(s - cur) < .001f; });
        if (h && !known) { scale_list.push_back(cur); std::sort(scale_list.begin(), scale_list.end()); }
        std::vector<std::string> si;
        int sci = 0;
        for (size_t i = 0; i < scale_list.size(); i++) {
            float s = scale_list[i];
            bool std_one = std::any_of(std::begin(kScales), std::end(kScales), [s](float k) { return std::fabs(k - s) < .001f; });
            si.push_back(std::to_string(std::lround(s * 100)) + "%" + (s == 1 ? tr(" (권장)") : !std_one ? tr(" (사용자 지정)") : std::string()));
            if (std::fabs(s - cur) < .001f) sci = int(i);
        }
        scale_dd->set_items(si);
        scale_dd->set_current(sci);
        // resolution
        std::vector<std::string> mi;
        int mci = -1;
        if (h) {
            const Json &ms = o()["modes"];
            for (size_t i = 0; i < ms.size(); i++) {
                mi.push_back(ms[i]["label"].s() + (i == 0 ? tr(" (권장)") : ms[i]["custom"].truthy() ? tr(" (사용자 지정)") : std::string()));
                if (mci < 0 && o()["current"].is_obj() && ms[i]["w"].i() == o()["current"]["w"].i() && ms[i]["h"].i() == o()["current"]["h"].i()) mci = int(i);
            }
        }
        if (mi.empty()) mi.push_back("");
        mode_dd->set_items(mi);
        mode_dd->set_current(std::max(0, mci));
        int ri = 0;
        if (h) for (int i = 0; i < 4; i++) if (o()["rotation"].s() == kRots[i]) ri = i;
        rot_dd->set_current(ri);
        // several displays
        bool multi = n > 1 && h;
        multi_head->set_visible(n > 1);
        prim_row->set_visible(multi);
        use_row->set_visible(multi);
        if (h) {
            prim_tg->set_checked(o()["primary"].truthy(), false);
            prim_tg->set_enabled(!o()["primary"].truthy() && o()["enabled"].truthy());
            use_tg->set_checked(o()["enabled"].truthy(), false);
        }
        side_row->set_visible(multi && !o()["primary"].truthy() && o()["enabled"].truthy());
        if (h) {
            std::string sd = o()["side"].s();
            int k = 0;
            for (int i = 0; i < 4; i++) if (sd == kSides[i]) k = i;
            side_dd->set_current(k);
            if (sd.empty()) side_dd->set_text(tr("미러링"));   // overlapping: none of the four sides
        }
        // refresh rate
        std::vector<std::string> rt;
        int rci = 0;
        if (h) {
            const Json &rs = o()["rates"];
            long long curr = o()["current"].is_obj() ? std::llround(o()["current"]["r"].d(0)) : -1;
            for (size_t i = 0; i < rs.size(); i++) { rt.push_back(std::to_string(rs[i].i()) + "Hz"); if (rs[i].i() == curr) rci = int(i); }
        }
        if (rt.empty()) rt.push_back("");
        rate_dd->set_items(rt);
        rate_dd->set_current(rci);
        bool vc = !h || o()["vrrCapable"].truthy();
        vrr_row->set_subtitle(vc ? tr("게임에서 화면 찢어짐을 줄입니다 (FreeSync / G-SYNC)") : tr("이 디스플레이는 VRR을 지원하지 않습니다"));
        vrr_row->set_enabled(h && o()["vrrCapable"].truthy());
        long long vp = h ? o()["vrr"].i(0) : 0;
        vrr_dd->set_current(vp >= 0 && vp <= 2 ? int(vp) : 0);
        hdr_row->set_visible(h && o()["hdrCapable"].truthy());
        if (h) hdr_tg->set_checked(o()["hdr"].truthy(), false);
        wcg_row->set_visible(h && o()["wcgCapable"].truthy() && !o()["hdr"].truthy());
        if (h) wcg_tg->set_checked(o()["wcg"].truthy(), false);
    }

    // ---- writes
    // brightness while dragging: one write at a time, the newest value next
    void set_bright(float v) {
        if (bright_busy) { bright_next = v; has_next = true; return; }
        bright_busy = true;
        ctx->call("display.set_brightness", Json::arr({double(v)}), guard([this](const Json &) {
            bright_busy = false;
            if (has_next) { has_next = false; set_bright(bright_next); }
        }));
    }
    // a change through kscreen-doctor, then the outputs again: the lists show what the output really has
    void apply(const char *fn, Json args, std::string fail) {
        ctx->call(fn, std::move(args), guard([this, fail](const Json &r) {
            Json res = r;
            load_outputs([this, res, fail] {
                if (!ok(res)) ctx->toast(fail, "g:cross");
                else if (!res["token"].s().empty()) ask_keep(res);
            });
        }));
    }
    void toggle(const char *fn, bool on, std::string fail) {
        if (!have_o()) return;
        ctx->call(fn, Json::arr({o()["name"].s(), on}), guard([this, fail](const Json &r) {
            Json res = r;
            load_outputs([this, res, fail] { if (!ok(res)) ctx->toast(fail, "g:cross"); });
        }));
    }

    // ---- "keep these display settings?" with a 15 s countdown; no answer = back to the old mode
    std::string keep_line() const { return arg(tr("%1초 후 이전 디스플레이 설정으로 돌아갑니다."), keep_left); }
    void ask_keep(const Json &r) {
        keep = r;
        keep_out = have_o() ? o()["name"].s() : "";
        keep_left = 15;
        keep_text = new Label(keep_line(), 13);
        keep_text->wrap = true;
        keep_text->tone = Tone::Secondary;
        keep_dlg = Dialog::open(ctx->window(), tr("이 디스플레이 설정을 유지할까요?"), "", {tr("변경 내용 유지"), tr("되돌리기")},
                                guard([this](int i) { keep_dlg = nullptr; if (i == 0) keep_now(); else revert_now(); }), 0, 1, keep_text);
        keep_dlg->width = 420;
        tick();
    }
    void tick() {
        keep_timer = Loop::get().after(1000, guard([this] {
            keep_timer = -1;
            if (!keep_dlg) return;
            if (--keep_left <= 0) { keep_dlg->finish(1); return; }   // done(1) = 되돌리기
            keep_text->set_text(keep_line());
            tick();
        }));
    }
    void stop_timer() { if (keep_timer >= 0) { Loop::get().cancel(keep_timer); keep_timer = -1; } }
    void keep_now() {
        stop_timer();
        if (keep.is_obj()) ctx->call("display.confirm_mode", Json::arr({keep["token"]}), [](const Json &) {});
        keep = Json();
    }
    void revert_now() {
        stop_timer();
        Json k = keep;
        keep = Json();
        if (!k.is_obj()) return;
        std::string out = keep_out;
        ctx->call("display.confirm_mode", Json::arr({k["token"]}), guard([this, k, out](const Json &) {
            ctx->call("display.revert_mode", Json::arr({out, k["old"]}), guard([this](const Json &) { load_outputs({}); }));
        }));
    }
};

DS_SETTINGS_PAGE("display", DisplayPage);
} // namespace
} // namespace ds::settings
