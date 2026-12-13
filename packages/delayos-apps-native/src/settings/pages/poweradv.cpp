// 하는 일: 고급 전원 설정 페이지예요. 전원 연결됨 / 배터리 사용 중 / 배터리 부족 프로필마다 화면 어둡게·끄기·절전 시간, 배터리 기준과 위험 잔량 동작.
// 부르는 곳: app.cpp 가 registry id "poweradv" 로 만들어요. 뒷단: sb/power.cpp (system.power_adv, set_power_adv, set_battery_level).
// Port of qml/pages/PowerAdvanced.qml.
#include "../s5util.h"
#include <algorithm>

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace s5;

const long long TIMES[] = {30, 60, 120, 300, 600, 900, 1800, 3600, 0};
std::string tlabel(long long s) {
    if (s == 0) return tr("안 함");
    if (s % 60) return s < 60 ? arg(tr("%1초"), s) : arg(tr("%1분 %2초"), std::to_string(s / 60), std::to_string(s % 60));
    return s < 3600 || s % 3600 ? arg(tr("%1분"), s / 60) : arg(tr("%1시간"), s / 3600);
}
// a saved time that is not in the list is shown as its own entry
std::vector<long long> tlist(long long cur) {
    std::vector<long long> l;
    for (long long s : TIMES) if (s > 0) l.push_back(s);
    if (cur > 0 && std::find(l.begin(), l.end(), cur) == l.end()) { l.push_back(cur); std::sort(l.begin(), l.end()); }
    l.push_back(0);
    return l;
}

class PowerAdvPage : public Page {
public:
    struct Cell { Dropdown *dd; std::string prof, kind; std::vector<long long> vals; };
    struct Block { Box *box; bool bat; };
    Json a;
    std::vector<Cell> cells;
    std::vector<Block> blocks;
    std::vector<SettingsRow *> bat_rows;
    SectionHeader *bat_head = nullptr;
    Dropdown *low_dd = nullptr, *crit_dd = nullptr, *act_dd = nullptr;
    std::vector<int> act_vals;
    static constexpr int LOW[6] = {5, 10, 15, 20, 25, 30}, CRIT[5] = {2, 3, 5, 7, 10};

    void build(Box *b) override {
        struct P { const char *prof, *title; bool bat; };
        static const P profs[] = {{"AC", "전원 연결됨", false}, {"Battery", "배터리 사용 중", true}, {"LowBattery", "배터리 부족", true}};
        struct K { const char *kind, *title, *icon; };
        static const K kinds[] = {{"dim", "다음 시간 후 화면 어둡게", "g:monitor"}, {"screen", "다음 시간 후 화면 끄기", "g:monitor"},
                                  {"sleep", "다음 시간 후 절전 모드로 전환", "g:moon"}};
        // one block per PowerDevil profile; the battery ones only on a PC with a battery
        for (auto &p : profs) {
            auto *blk = b->add<Box>(Box::Column, 4);
            blk->add<SectionHeader>(tr(p.title));
            for (auto &k : kinds) {
                std::string prof = p.prof, kind = k.kind;
                size_t idx = cells.size();
                auto *dd = dropdown_row(blk, tr(k.title), "", k.icon, {tr("안 함")}, 0, [this, idx](int i) {
                    Cell &c = cells[idx];
                    apply("system.set_power_adv", Json::arr({c.prof, c.kind, c.vals[i]}));
                });
                cells.push_back({dd, prof, kind, {}});
            }
            blk->set_visible(!p.bat);
            blocks.push_back({blk, p.bat});
        }
        bat_head = b->add<SectionHeader>(tr("배터리 부족 기준"));
        std::vector<std::string> lo, cr;
        for (int v : LOW) lo.push_back(std::to_string(v) + "%");
        for (int v : CRIT) cr.push_back(std::to_string(v) + "%");
        SettingsRow *r1 = nullptr, *r2 = nullptr, *r3 = nullptr;
        low_dd = dropdown_row(b, tr("배터리 부족으로 볼 잔량"), tr("이 아래로 내려가면 '배터리 부족' 설정을 씁니다"), "battery-low", lo, 1,
                              [this](int i) { apply("system.set_battery_level", Json::arr({"low", LOW[i]})); }, 0, &r1);
        crit_dd = dropdown_row(b, tr("배터리 위험 잔량"), "", "battery-caution", cr, 2,
                               [this](int i) { apply("system.set_battery_level", Json::arr({"critical", CRIT[i]})); }, 0, &r2);
        act_vals = {1, 8, 0};
        act_dd = dropdown_row(b, tr("배터리가 위험 잔량이면"), "", "g:power", act_labels(), 0,
                              [this](int i) { apply("system.set_battery_level", Json::arr({"action", act_vals[i]})); }, 200, &r3);
        bat_rows = {r1, r2, r3};
        bat_head->set_visible(false);
        for (auto *r : bat_rows) r->set_visible(false);
    }

    std::vector<std::string> act_labels() {
        std::vector<std::string> o;
        for (int v : act_vals)
            o.push_back(v == 0 ? tr("아무것도 안 함") : v == 1 ? tr("절전") : v == 2 ? tr("최대 절전") : tr("시스템 종료"));
        return o;
    }

    void shown() override { load(); }

    void load() {
        ctx->call("system.power_adv", Json::arr(), guard([this](const Json &r) {
            if (r.has("error")) return;
            a = r;
            fill();
        }));
    }

    // a value that was not saved goes back to the saved one (fresh read), with a toast
    void apply(const char *fn, Json args) {
        ctx->call(fn, std::move(args), guard([this](const Json &r) {
            if (!r.has("error") && r["ok"].truthy()) { load(); return; }
            load();
            ctx->toast(tr("전원 설정을 바꾸지 못했습니다"), "g:cross");
        }));
    }

    void fill() {
        bool bat = a["battery"].truthy();
        for (auto &bl : blocks) if (bl.bat) bl.box->set_visible(bat);
        for (auto &c : cells) {
            long long cur = a["profiles"][c.prof][c.kind].i();
            c.vals = tlist(cur);
            std::vector<std::string> items;
            for (long long s : c.vals) items.push_back(tlabel(s));
            c.dd->set_items(items);
            c.dd->set_current(int(std::find(c.vals.begin(), c.vals.end(), cur) - c.vals.begin()));
        }
        bat_head->set_visible(bat);
        for (auto *r : bat_rows) r->set_visible(bat);
        auto idx = [](const int *arr, int n, int v, int def) { for (int i = 0; i < n; i++) if (arr[i] == v) return i; return def; };
        low_dd->set_current(idx(LOW, 6, int(a["lowLevel"].i(10)) ? int(a["lowLevel"].i(10)) : 10, 0));
        crit_dd->set_current(idx(CRIT, 5, int(a["criticalLevel"].i(5)) ? int(a["criticalLevel"].i(5)) : 5, 0));
        act_vals = {1};
        if (a["canHibernate"].b()) act_vals.push_back(2);
        act_vals.push_back(8);
        act_vals.push_back(0);
        act_dd->set_items(act_labels());
        int ca = a.has("criticalAction") ? int(a["criticalAction"].i()) : 1;
        act_dd->set_current(std::max(0, int(std::find(act_vals.begin(), act_vals.end(), ca) - act_vals.begin())));
        ctx->window()->request_layout();
    }
};
} // namespace
DS_SETTINGS_PAGE("poweradv", PowerAdvPage);
} // namespace ds::settings
