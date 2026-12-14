// 하는 일: 전원 및 배터리 페이지예요. 전원 모드(최고 성능/균형/절전), 게임 모드, 화면 끄기·절전 시간, 전원 단추·덮개 동작, 충전 한도.
// 부르는 곳: app.cpp 가 registry id "power" 로 만들어요. 뒷단: sb/power.cpp (system.power …), delay-perfmode, delay-gamemode.
// Port of qml/pages/Power.qml.
#include "../s5util.h"
#include <algorithm>

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace s5;

struct PerfMode { const char *id, *name; std::vector<const char *> lines; };
// DelayUI PerfModes.js: names and what each mode really changes (shown before switching)
const std::vector<PerfMode> &perf_modes() {
    static const std::vector<PerfMode> m = {
        {"performance", "최고 성능", {"전원 프로필: 성능 (CPU가 더 빨리, 더 높은 클럭으로)", "효과와 애니메이션은 이 PC의 기본 그대로", "배터리를 더 빨리 써요"}},
        {"balanced", "균형", {"성능과 전력 소비의 균형 (이 PC의 기본)", "모든 효과와 애니메이션 켬", "전원 프로필과 화면 주사율은 원래대로"}},
        {"saver", "절전", {"전원 프로필: 절전, 화면 60Hz (더 높은 주사율로 쓰는 중이면)", "블러 · 창 효과 · 애니메이션 끔, 불투명한 패널", "앱 미리 시작 끔: 대기 메모리 약 70 MB 적게"}},
    };
    return m;
}
std::string canon(const std::string &id) {
    if (id == "normal" || id == "gaming") return "balanced";
    if (id == "minimal") return "saver";
    return (id == "performance" || id == "saver") ? id : "balanced";
}
int mode_index(const std::string &id) {
    std::string c = canon(id);
    for (size_t i = 0; i < perf_modes().size(); i++) if (c == perf_modes()[i].id) return int(i);
    return 1;
}

std::string tlabel(long long s) {
    if (s == 0) return tr("안 함");
    if (s % 60) return s < 60 ? arg(tr("%1초"), s) : arg(tr("%1분 %2초"), std::to_string(s / 60), std::to_string(s % 60));
    return s < 3600 || s % 3600 ? arg(tr("%1분"), s / 60) : arg(tr("%1시간"), s / 3600);
}
const long long TIMES[] = {60, 120, 300, 600, 900, 1800, 3600, 0};
// a time that is not in the list (set in the KDE module, 45분) gets its own entry; 안 함 (0) stays last
std::vector<long long> tlist(long long cur) {
    std::vector<long long> l;
    for (long long s : TIMES) if (s > 0) l.push_back(s);
    if (cur > 0 && std::find(l.begin(), l.end(), cur) == l.end()) { l.push_back(cur); std::sort(l.begin(), l.end()); }
    l.push_back(0);
    return l;
}
std::vector<std::string> tmodel(const std::vector<long long> &l) {
    std::vector<std::string> o;
    for (long long s : l) {
        bool known = std::find(std::begin(TIMES), std::end(TIMES), s) != std::end(TIMES);
        o.push_back(tlabel(s) + (known ? "" : tr(" (사용자 지정)")));
    }
    return o;
}
std::string act_label(int a) {
    switch (a) {
    case 0: return tr("아무것도 안 함");
    case 1: return tr("절전");
    case 2: return tr("최대 절전");
    case 8: return tr("시스템 종료");
    case 16: return tr("무엇을 할지 묻기");
    case 32: return tr("화면 잠금");
    case 64: return tr("화면 끄기");
    }
    return tr("사용자 지정");
}

class PowerPage : public Page {
public:
    Json p;
    std::string mode = "balanced";
    bool game = false;
    Box *battery = nullptr;
    Label *bat_pct = nullptr, *bat_status = nullptr;
    Segmented *seg = nullptr;
    SettingsRow *game_row = nullptr, *lid_row = nullptr, *charge_row = nullptr;
    Toggle *game_sw = nullptr;
    Dropdown *screen_dd = nullptr, *sleep_dd = nullptr, *btn_dd = nullptr, *lid_dd = nullptr, *chg_dd = nullptr;
    std::vector<long long> screen_t, sleep_t;
    std::vector<int> btn_acts, lid_acts;
    static constexpr int LIMITS[5] = {100, 90, 80, 70, 60};

    void build(Box *b) override {
        battery = b->add<Box>(Box::Row, 16);
        battery->fixed_h = 84; battery->padding(18); battery->bg = theme::get().card(); battery->radius = theme::T::rMd;
        battery->set_visible(false);
        battery->add<Icon>("battery-full", 36)->full_colour = false;
        auto *col = battery->add<Box>(Box::Column, 2);
        col->valign = Align::Center;
        bat_pct = col->add<Label>("", 24, Weight::SemiBold);
        bat_status = col->add<Label>("", 13);
        bat_status->tone = Tone::Secondary;

        b->add<SectionHeader>(tr("전원"));
        SettingsRow *pr = row(b, tr("전원 모드"), tr("성능과 배터리 사용의 균형 · 제어 센터에서도 바꿀 수 있어요"), "speedometer");
        key(pr, "p-perfmode");
        std::vector<Segmented::Item> items;
        for (auto &m : perf_modes()) items.push_back({tr(m.name), {}});
        seg = new Segmented(std::move(items), 1, [this](int i) { ask_mode(perf_modes()[i].id); });
        pr->set_control(seg);

        SettingsRow *gr = nullptr;
        game_sw = toggle_row(b, tr("게임 모드"), tr("게임할 때 켜세요 · 제어 센터 또는 Win+G (Android 게임 중에는 제외)"), "input-gaming",
                             [this](Toggle *, bool on) { set_game(on); }, &gr);
        game_row = gr;
        key(gr, "p-gamemode");

        b->add<SectionHeader>(tr("화면 및 절전"));
        screen_t = tlist(600);
        SettingsRow *sr = nullptr;
        screen_dd = dropdown_row(b, tr("다음 시간 후 화면 끄기"), "", "g:monitor", tmodel(screen_t), 0,
                                 [this](int i) { apply("system.set_timeout", Json::arr({"screen", screen_t[i]}), tr("화면 끄기 시간을 바꾸지 못했습니다")); }, 0, &sr);
        key(sr, "p-sleep");
        sleep_t = tlist(1800);
        sleep_dd = dropdown_row(b, tr("다음 시간 후 절전 모드로 전환"), "", "g:moon", tmodel(sleep_t), 0,
                                [this](int i) { apply("system.set_timeout", Json::arr({"sleep", sleep_t[i]}), tr("절전 시간을 바꾸지 못했습니다")); });

        b->add<SectionHeader>(tr("전원 단추 및 덮개"));
        SettingsRow *br = nullptr;
        btn_acts = {8, 1, 16, 32, 64, 0};
        btn_dd = dropdown_row(b, tr("전원 단추를 누르면"), "", "g:power", acts(btn_acts), 0,
                              [this](int i) { apply("system.set_button", Json::arr({btn_acts[i]}), tr("전원 단추 동작을 바꾸지 못했습니다")); }, 220, &br);
        key(br, "p-button");
        lid_acts = {1, 32, 64, 8, 0};
        lid_dd = dropdown_row(b, tr("노트북 덮개를 닫으면"), "", "computer-laptop", acts(lid_acts), 0,
                              [this](int i) { apply("system.set_lid", Json::arr({lid_acts[i]}), tr("덮개 동작을 바꾸지 못했습니다")); }, 220, &lid_row);
        key(lid_row, "p-lid");
        lid_row->set_visible(false);
        std::vector<std::string> lm;
        for (int v : LIMITS) lm.push_back(v == 100 ? tr("끝까지 충전 (100%)") : arg(tr("%1%에서 충전 멈춤"), v));
        chg_dd = dropdown_row(b, tr("충전 한도"), tr("늘 전원을 꽂아 쓰는 노트북은 80%에서 멈추면 배터리가 오래갑니다"), "battery-full", lm, 0,
                              [this](int i) { set_limit(LIMITS[i]); }, 220, &charge_row);
        key(charge_row, "p-charge");
        charge_row->set_visible(false);
        auto *adv = row(b, tr("고급 전원 설정"), tr("배터리 사용 중, 배터리 부족일 때 따로 정하는 옵션"), "configure");
        adv->chevron = true;
        adv->clicked = [this] { ctx->navigate("poweradv"); };
    }

    std::vector<std::string> acts(const std::vector<int> &l) {
        std::vector<std::string> o;
        for (int a : l) o.push_back(act_label(a));
        return o;
    }

    void shown() override { load(); refresh_mode(); }

    // a value that was not saved goes back to the saved one (fresh read), with a toast
    void apply(const char *fn, Json args, const std::string &fail) {
        ctx->call(fn, std::move(args), guard([this, fail](const Json &r) {
            if (!r.has("error") && r["ok"].truthy()) { load(); return; }
            load();
            ctx->toast(fail, "g:cross");
        }));
    }

    void load() {
        ctx->call("system.power", Json::arr(), guard([this](const Json &r) {
            if (r.has("error")) return;
            p = r;
            fill();
        }));
    }

    void fill() {
        const Json &bat = p["battery"];
        battery->set_visible(bat.truthy());
        if (bat.truthy()) {
            bat_pct->set_text(std::to_string(bat["percent"].i()) + "%");
            std::string st = bat["status"].str();
            static const std::pair<const char *, const char *> names[] = {
                {"Charging", "충전 중"}, {"Discharging", "배터리 사용 중"}, {"Full", "완전히 충전됨"},
                {"Not charging", "충전 안 함"}, {"Unknown", "상태를 알 수 없음"}};
            std::string label = st;
            for (auto &n : names) if (st == n.first) label = tr(n.second);
            bat_status->set_text(label);
        }
        long long scr = p["screenOff"].i() == 0 && p.has("screenOff") ? 0 : (p["screenOff"].i() ? p["screenOff"].i() : 600);
        long long slp = p["sleepAction"].i() == 0 && p.has("sleepAction") ? 0 : (p["sleep"].i() ? p["sleep"].i() : 1800);
        screen_t = tlist(scr);
        screen_dd->set_items(tmodel(screen_t));
        screen_dd->set_current(int(std::find(screen_t.begin(), screen_t.end(), scr) - screen_t.begin()));
        sleep_t = tlist(slp);
        sleep_dd->set_items(tmodel(sleep_t));
        sleep_dd->set_current(int(std::find(sleep_t.begin(), sleep_t.end(), slp) - sleep_t.begin()));
        // 최대 절전 only where it can work, the logout screen only for the button
        bool hib = p["canHibernate"].b();
        btn_acts = {8, 1}; if (hib) btn_acts.push_back(2);
        for (int a : {16, 32, 64, 0}) btn_acts.push_back(a);
        lid_acts = {1}; if (hib) lid_acts.push_back(2);
        for (int a : {32, 64, 8, 0}) lid_acts.push_back(a);
        int bcur = p.has("button") ? int(p["button"].i()) : 8, lcur = p.has("lid") ? int(p["lid"].i()) : 1;
        auto items_with = [&](std::vector<int> &acts_, int cur) {
            auto o = acts(acts_);
            int idx = int(std::find(acts_.begin(), acts_.end(), cur) - acts_.begin());
            if (idx >= int(acts_.size())) { acts_.push_back(-1); o.push_back(act_label(cur)); idx = int(acts_.size()) - 1; }   // 사용자 지정
            return std::make_pair(o, idx);
        };
        auto bi = items_with(btn_acts, bcur);
        btn_dd->set_items(bi.first);
        btn_dd->set_current(bi.second);
        lid_row->set_visible(p["hasLid"].truthy());
        auto li = items_with(lid_acts, lcur);
        lid_dd->set_items(li.first);
        lid_dd->set_current(li.second);
        int cl = int(p["chargeLimit"].i());
        charge_row->set_visible(cl > 0);
        if (cl > 0) {
            int cc = cl >= 100 ? 100 : cl;
            int idx = int(std::find(std::begin(LIMITS), std::end(LIMITS), cc) - std::begin(LIMITS));
            if (idx < 5) chg_dd->set_current(idx);
        }
        ctx->window()->request_layout();
    }

    void set_limit(int v) {
        ctx->call("system.set_charge_limit", Json::arr({v}), guard([this](const Json &r) {
            if (!(r["ok"].truthy() && !r.has("error")) && !r["cancelled"].truthy())
                ctx->toast(tr("충전 한도를 바꾸지 못했습니다"), "g:cross");
            load();
        }));
    }

    // ---- 전원 모드 / 게임 모드
    void refresh_mode() {
        ctx->call("system.perfmode", Json::arr(), guard([this](const Json &r) {
            if (r["mode"].str().empty()) return;
            mode = r["mode"].str();
            seg->set_current(mode_index(mode));
        }));
        refresh_game();
    }
    void refresh_game() {
        ctx->call("system.gamemode", Json::arr(), guard([this](const Json &r) {
            if (r.has("error")) return;
            game = r["on"].b();
            game_sw->set_checked(game, false);
            game_row->set_subtitle(game ? tr("켜짐 · 최고 성능 전원, 창 효과와 백그라운드 작업 멈춤")
                                        : tr("게임할 때 켜세요 · 제어 센터 또는 Win+G (Android 게임 중에는 제외)"));
        }));
    }
    void set_game(bool on) {
        ctx->call("system.set_gamemode", Json::arr({on}), guard([this](const Json &r) {
            if (!(r["ok"].truthy() && !r.has("error"))) ctx->toast(tr("게임 모드를 바꾸지 못했습니다"), "g:cross");
            refresh_game();
        }));
    }
    void ask_mode(const std::string &m) {
        if (canon(m) == canon(mode)) return;
        const PerfMode &pm = perf_modes()[mode_index(m)];
        auto *lines = new Box(Box::Column, 6);
        for (const char *l : pm.lines) {
            auto *r = lines->add<Box>(Box::Row, 9);
            auto *dot = r->add<Box>(Box::Row);
            dot->fixed_w = dot->fixed_h = 5; dot->radius = 2.5f; dot->bg = theme::get().accentText(); dot->valign = Align::Start;
            auto *t = r->add<Label>(tr(l), 13);
            t->wrap = true; t->stretch = 1;
        }
        std::string id = pm.id;
        Dialog::open(ctx->window(), arg(tr("%1 모드로 바꿀까요?"), tr(pm.name)), tr("바로 적용돼요. 언제든 되돌릴 수 있어요."),
                     {tr("전환"), tr("취소")}, guard([this, id](int i) {
                         if (i == 0) apply_mode(id);
                         else seg->set_current(mode_index(mode));
                     }), 0, 1, lines);
        seg->set_current(mode_index(mode));
    }
    void apply_mode(const std::string &m) {
        mode = m;
        seg->set_current(mode_index(m));
        ctx->call("system.set_perfmode", Json::arr({m}), guard([this](const Json &) { refresh_mode(); }));
    }
};
} // namespace
DS_SETTINGS_PAGE("power", PowerPage);
} // namespace ds::settings
