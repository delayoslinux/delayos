// 하는 일: 설정 › 업데이트 및 드라이버 페이지예요. '업데이트 확인'은 확인만 하고, '모두 설치'를 눌렀을 때만 설치해요
//          (시스템 pacman 다음에 앱 flatpak). 업데이트 알림 스위치, 드라이버 추천 목록과 설치.
// 부르는 곳: app.cpp 가 registry id "update" 로 만들어요. 뒷단: sb/updates.cpp (pkgs.check_updates, drivers.detect),
//            설치는 pkexec delay-sys-helper upgrade / install / gpu-setup.
// Port of qml/pages/Update.qml. Nothing is checked by itself: opening the page shows the last result.
#include "../s5util.h"
#include "../widgets.h"
#include "ui/theme.h"
#include <ctime>
#include <map>
#include <regex>

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace s5;

constexpr const char *HELPER = "/usr/lib/delayos/delay-sys-helper";

// the 48 px round tile with the page's nav icon (accent tint over the card)
class UpdIcon : public Widget {
public:
    UpdIcon() { fixed_w = fixed_h = 48; valign = Align::Center; }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = theme::get();
        c.round(rect, 24, t.dark ? t.card() : Color::rgb(0xFFFFFF));
        c.round(rect, 24, t.accent.with_alpha(t.dark ? .14f : .10f));
        draw_icon(c, "/usr/share/delayos/apps/settings/qml/glyphs/nav-update.svg", {rect.x + 11, rect.y + 11, 26, 26});
    }
};

std::string stamp() {
    time_t now = time(nullptr);
    struct tm lt{};
    localtime_r(&now, &lt);
    char hm[8];
    snprintf(hm, sizeof hm, "%02d:%02d", lt.tm_hour, lt.tm_min);
    return arg(tr("%1월 %2일 "), std::to_string(lt.tm_mon + 1), std::to_string(lt.tm_mday)) + hm;
}

class UpdatePage : public Page {
public:
    Json upd;                       // pkgs.check_updates; null until checked
    bool checking = false;
    std::string phase, line;        // phase "", "pacman", "flatpak"
    float progress = 0;
    Json drv = Json::arr();
    bool drv_loading = true;
    std::string drv_job, drv_line;
    std::string last_check, last_result;
    bool notify_on = false;

    Label *title = nullptr, *sub = nullptr;
    Button *act = nullptr;
    ProgressBar *bar = nullptr;
    Expander *list = nullptr;
    SettingsRow *notify_row = nullptr;
    Toggle *notify_tg = nullptr;
    Spinner *drv_spin = nullptr;
    Box *drv_box = nullptr;
    std::map<std::string, SettingsRow *> drv_rows;   // slot -> row (an install line changes only its subtitle)

    void build(Box *b) override {
        auto *card = b->add<CardBox>(Box::Column, 10);
        card->padding(18);
        key(card, "check");
        auto *rw = card->add<Box>(Box::Row, 16);
        rw->add<UpdIcon>();
        auto *info = rw->add<Box>(Box::Column, 2);
        info->stretch = 1;
        info->valign = Align::Center;
        title = info->add<Label>("", 17, Weight::SemiBold);
        sub = info->add<Label>("", 12);
        sub->tone = Tone::Secondary;
        sub->wrap = true;
        act = rw->add<Button>("", [this] { if (has_updates()) update_all(); else check(); });
        act->fixed_h = 32;
        act->valign = Align::Center;
        bar = card->add<ProgressBar>(0);

        list = b->add<Expander>(tr("업데이트 목록"), tr("자세한 버전 정보"), "view-list-details", false);
        list->pad[0] = 4;

        notify_on = sk::kread("delayosrc", "Updates", "Notify") == "true";
        last_result = sk::kread("delayosrc", "Updates", "LastResult");
        notify_tg = toggle_row(b, tr("업데이트 알림"), "", "g:autoupdate", [this](Toggle *, bool on) {
            notify_on = on;
            sk::kwrite("delayosrc", "Updates", "Notify", on ? "true" : "false");
            sync();
        }, &notify_row);
        key(notify_row, "autoupdate");
        auto *st = row(b, tr("딜레이스토어"), tr("앱 업데이트 및 새 앱"), "g:bag");
        st->chevron = true;
        st->clicked = [] { sk::detach({"delay-store", "--installed"}); };

        // drivers
        auto *hd = b->add<Box>(Box::Row, 8);
        hd->pad[0] = 28 - 12;
        auto *sh = hd->add<SectionHeader>(tr("드라이버"));
        sh->stretch = 1;
        key(sh, "drivers");
        auto *open = hd->add<Button>(tr("드라이버 앱 열기"), [] { sk::detach({"delay-drivers"}); });
        open->variant = Button::Ghost;
        open->valign = Align::Center;
        drv_spin = b->add<Spinner>(22);
        drv_box = b->add<Box>(Box::Column, 4);
        sync();
    }

    void shown() override { if (drv_job.empty()) load_drivers(); }

    bool has_updates() const { return upd.is_obj() && upd["count"].i() > 0; }

    void sync() {
        title->set_text(!phase.empty() ? (phase == "pacman" ? tr("시스템 업데이트 설치 중") : tr("앱 업데이트 설치 중"))
                        : checking ? tr("업데이트 확인 중…")
                        : !upd.is_obj() ? tr("업데이트 확인")
                        : has_updates() ? arg(tr("업데이트 %1개를 사용할 수 있습니다"), upd["count"].i()) : tr("최신 상태입니다"));
        sub->set_text(!phase.empty() ? line
                      : has_updates() ? tr("시스템 ") + std::to_string(upd["pacman"].size()) + tr("개 · 앱 ") + std::to_string(upd["flatpak"].size()) + tr("개")
                                          + (upd["kernel"].truthy() ? tr(" · 설치 후 다시 시작해야 합니다") : std::string())
                      : !last_check.empty() ? tr("마지막 확인: ") + last_check
                      : checking ? tr("확인하는 중…")
                      : !last_result.empty() ? last_result : tr("아직 확인하지 않았습니다"));
        act->set_visible(phase.empty());
        act->set_text(has_updates() ? tr("모두 설치") : tr("업데이트 확인"));
        act->variant = has_updates() ? Button::Accent : Button::Ghost;
        act->set_enabled(!checking);
        bar->set_visible(!phase.empty());
        bar->indeterminate = progress <= 0;
        bar->set_value(progress);
        list->set_visible(has_updates());
        notify_tg->set_checked(notify_on, false);
        notify_row->set_subtitle(notify_on ? tr("업데이트가 나오면 알림으로 알려 줍니다. 설치는 직접 할 때만 합니다.")
                                           : tr("꺼져 있습니다. 업데이트는 이 화면에서 직접 확인하세요."));
        drv_spin->set_visible(drv_loading);
    }

    void fill_list() {
        list->body->clear();
        if (!upd.is_obj()) return;
        for (const char *k : {"pacman", "flatpak"}) {
            const Json &a = upd[k];
            for (size_t i = 0; i < a.size(); i++) {
                auto *r = list->body->add<Box>(Box::Row, 8);
                r->pad[3] = 48;
                auto *n = r->add<Label>(a[i]["name"].s(), 12);
                n->stretch = 1;
                auto *v = r->add<Label>((a[i]["from"].s().empty() ? std::string() : a[i]["from"].s() + " → ") + a[i]["to"].s(), 12);
                v->tone = Tone::Secondary;
            }
        }
    }

    void check() {
        checking = true;
        sync();
        ctx->call("pkgs.check_updates", Json::arr(), guard([this](const Json &r) {
            checking = false;
            if (r.has("error")) { ctx->toast(tr("업데이트를 확인하지 못했습니다. 인터넷 연결을 확인하세요"), "g:cross"); sync(); return; }
            upd = r;
            last_check = stamp();
            sk::kwrite("delayosrc", "Updates", "LastResult",
                       r["count"].i() ? arg(tr("업데이트 %1개 사용 가능"), r["count"].i()) : tr("최신 상태 · ") + stamp());
            fill_list();
            sync();
        }));
    }

    // installing starts only here, from 모두 설치 (no automatic install): system (pacman) first, then apps (flatpak)
    void update_all() {
        progress = 0;
        line = tr("업데이트를 준비하는 중…");
        if (upd["pacman"].size()) {
            phase = "pacman";
            ctx->spawn("upd-pacman", {"pkexec", HELPER, "upgrade"}, guard([this](std::string_view l) { pacman_line(std::string(l)); }),
                       guard([this](int rc) { if (rc == 0) start_flatpak(); else finish(rc); }));
            sync();
        } else start_flatpak();
    }
    void pacman_line(const std::string &l) {
        line = l;
        // "( 3/10) upgrading …": downloads up to 45 %, installing the rest
        static const std::regex re(R"(^\(\s*(\d+)/(\d+)\)\s+(upgrading|installing|checking|loading|reinstalling))");
        std::smatch m;
        if (std::regex_search(l, m, re)) {
            float a = std::stof(m[1]), n = std::stof(m[2]);
            std::string w = m[3];
            progress = .45f + .5f * (n > 0 ? a / n : 0) * (w == "upgrading" || w == "installing" || w == "reinstalling" ? 1 : .2f);
        } else if (sk::contains(l, "downloading")) progress = std::min(.45f, progress + .01f);
        else if (sk::starts(l, ":: Retrieving")) progress = .05f;
        sync();
    }
    void start_flatpak() {
        if (upd["flatpak"].size()) {
            phase = "flatpak";
            ctx->spawn("upd-flatpak", {"flatpak", "update", "-y", "--noninteractive"}, guard([this](std::string_view lv) {
                line = std::string(lv);
                static const std::regex re(R"((\d+)/(\d+))");
                std::smatch m;
                if (std::regex_search(line, m, re)) { float n = std::stof(m[2]); if (n > 0) progress = (std::stof(m[1]) - 1) / n; }
                sync();
            }), guard([this](int rc) { finish(rc); }));
            sync();
        } else finish(0);
    }
    void finish(int code) {
        phase.clear();
        if (code == 0) {
            ctx->toast(tr("업데이트를 설치했습니다"));
            sk::kwrite("delayosrc", "Updates", "LastResult", tr("최신 상태 · ") + stamp());
            check();
        } else if (!Ctx::cancelled(code)) ctx->toast(tr("업데이트를 완료하지 못했습니다"), "g:cross");
        sync();
    }

    // ---- drivers
    void load_drivers() {
        drv_loading = true;
        sync();
        ctx->call("drivers.detect", Json::arr(), guard([this](const Json &r) {
            drv_loading = false;
            if (r.is_arr()) drv = r;
            fill_drivers();
            sync();
        }));
    }
    void fill_drivers() {
        drv_box->clear();
        drv_rows.clear();
        for (size_t i = 0; i < drv.size(); i++) {
            const Json &d = drv[i];
            std::string slot = d["slot"].s();
            auto *r = drv_box->add<SettingsRow>(d["kind"].s() + " · " + d["name"].s(),
                                                drv_job == slot ? drv_line : tr("사용 중: ") + d["driver"].s() + tr("  ·  권장: ") + d["recommended"].s(), std::string());
            r->set_card(true);
            r->set_subtitle_lines(2);
            r->tile_icon = tint_name(d["icon"].s());   // QML SRow: an STile tinted like every row icon
            drv_rows[slot] = r;
            if (d["ok"].truthy()) {
                auto *l = new Label(tr("최신"), 12);
                l->color = theme::get().success();
                r->set_control(l);
            } else {
                Json dd = d;
                auto *btn = new Button(tr("설치"), [this, dd] { install(dd); });
                btn->variant = Button::Accent;
                btn->set_enabled(drv_job.empty());
                r->set_control(btn);
            }
        }
        ctx->window()->request_layout();
    }
    void install(const Json &d) {
        if (!drv_job.empty()) return;
        drv_job = d["slot"].s();
        drv_line = tr("설치를 준비하는 중…");
        std::vector<std::string> a{"pkexec", HELPER};
        if (d["action"].s() == "gpu-setup") a.push_back("gpu-setup");
        else {
            a.push_back("install");
            for (size_t i = 0; i < d["missing"].size(); i++) a.push_back(d["missing"][i].s());
        }
        fill_drivers();
        ctx->spawn("drv", a, guard([this](std::string_view l) {
            drv_line = std::string(l);
            auto it = drv_rows.find(drv_job);
            if (it != drv_rows.end()) it->second->set_subtitle(drv_line);
        }), guard([this](int code) {
            drv_job.clear();
            load_drivers();
            ctx->toast(code == 0 ? tr("드라이버를 설치했습니다. 다시 시작하면 적용됩니다.") : tr("드라이버를 설치하지 못했습니다"), code == 0 ? "g:check" : "g:cross");
        }));
    }
};

DS_SETTINGS_PAGE("update", UpdatePage);
} // namespace
} // namespace ds::settings
