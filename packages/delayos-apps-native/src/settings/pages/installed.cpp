// 하는 일: 설정 › 앱 › 설치된 앱 페이지예요. 설치된 앱을 찾아보고(이름·크기 순), 열고, 지워요.
// 부르는 곳: app.cpp 가 registry id "installed" 로 만들어요. 뒷단: sb/installed.cpp (pkgs.installed_apps / uninstall_argv).
// Port of Installed.qml.
#include <algorithm>
#include "../widgets.h"
#include "ui/edit.h"

namespace ds::settings {
namespace {
using namespace ds::ui;

class InstalledPage : public Page {
public:
    Json apps = Json::arr();
    std::string filter, removing, log;
    int sort_mode = 0;
    Label *count = nullptr;
    Box *list = nullptr;
    struct Row { SettingsRow *row; Label *log; Button *rm; std::string name, pkg; };
    std::vector<Row> rows;
    bool loading = true;

    void build(Box *b) override {
        auto *top = b->add<Box>(Box::Row, 10);
        top->pad[2] = 8;
        auto *f = top->add<TextField>(tr("앱 검색"), [this](const std::string &q) { filter = sk::lower(sk::strip(q)); apply_filter(); });
        f->glyph = "search";
        f->fixed_w = 260;
        top->add<Spacer>(0, 1);
        auto *sl = top->add<Label>(tr("정렬 기준:"), 12);
        sl->tone = Tone::Secondary;
        sl->valign = Align::Center;
        auto *dd = top->add<Dropdown>(std::vector<std::string>{tr("이름"), tr("크기")}, 0, [this](int i) { sort_mode = i; fill(); });
        dd->fixed_w = 120;
        count = b->add<Label>(tr("앱 목록을 불러오는 중…"), 12);
        count->tone = Tone::Secondary;
        list = b->add<Box>(Box::Column, 4);
    }

    void shown() override { load(); }

    void load() {
        loading = true;
        update_count();
        ctx->call("pkgs.installed_apps", Json::arr(), guard([this](const Json &r) {
            loading = false;
            if (!r.has("error")) apps = r;
            fill();
        }));
    }

    bool match(const Json &x) const {
        return filter.empty() || sk::contains(sk::lower(x["name"].str()), filter) || sk::contains(sk::lower(x["pkg"].str()), filter);
    }

    void update_count() {
        if (loading) { count->set_text(tr("앱 목록을 불러오는 중…")); return; }
        long long n = 0;
        for (auto &a : apps.items()) n += match(a);
        count->set_text(std::to_string(n) + tr("개 앱"));
    }

    // rows are built for the sorted list once; typing only hides rows
    void fill() {
        list->clear();
        rows.clear();
        std::vector<const Json *> v;
        for (auto &a : apps.items()) v.push_back(&a);
        if (sort_mode == 1)
            std::stable_sort(v.begin(), v.end(), [](const Json *x, const Json *y) { return (*x)["bytes"].i() > (*y)["bytes"].i(); });
        for (const Json *pa : v) {
            const Json &a = *pa;
            std::string src = a["source"].str();
            std::string from = src == "flatpak" ? "Flathub"
                             : src == "pacman" ? (sk::contains(a["pkg"].str(), "delayos") ? tr("DelayOS 저장소") : tr("Arch Linux 저장소"))
                             : tr("사용자");
            std::vector<std::string> parts;
            for (std::string x : {from, a["version"].str(), a["size"].str()}) if (!x.empty()) parts.push_back(x);
            auto *r = list->add<SettingsRow>(a["name"].str(), sk::join(parts, "  ·  "));
            r->set_card(true);
            r->set_subtitle_lines(2);
            r->icon = a["icon"].str().empty() ? "application-x-executable" : a["icon"].str();
            auto *ctl = new Box(Box::Row, 8);
            auto *lg = ctl->add<Label>("", 12);
            lg->tone = Tone::Secondary;
            lg->fixed_w = 200;
            lg->text_align = Align::End;
            lg->valign = Align::Center;
            lg->set_visible(removing == a["name"].str());
            if (removing == a["name"].str()) lg->set_text(log);
            std::string id = a["id"].str();
            ctl->add<Button>(tr("열기"), [id] { sk::detach({"gtk-launch", id}); });
            Json app = a;
            auto *rm = ctl->add<Button>(tr("제거"), [this, app] { confirm(app); });
            rm->set_enabled(a["removable"].truthy() && removing.empty());
            r->set_control(ctl);
            r->set_visible(match(a));
            rows.push_back({r, lg, rm, a["name"].str(), a["pkg"].str()});
        }
        apply_filter();
    }

    void apply_filter() {
        for (auto &r : rows) {
            bool m = filter.empty() || sk::contains(sk::lower(r.name), filter) || sk::contains(sk::lower(r.pkg), filter);
            r.row->set_visible(m);
        }
        update_count();
        ctx->window()->request_layout();
    }

    void set_busy() {
        for (auto &r : rows) {
            bool me = r.name == removing;
            r.log->set_visible(me);
            if (me) r.log->set_text(log);
        }
        for (auto &r : rows) {
            bool removable = false;
            for (auto &a : apps.items()) if (a["name"].str() == r.name && a["pkg"].str() == r.pkg) removable = a["removable"].truthy();
            r.rm->set_enabled(removable && removing.empty());
        }
    }

    void confirm(const Json &a) {
        Dialog::open(ctx->window(), sk::replace_all(tr("%1 제거"), "%1", a["name"].str()),
                     tr("이 앱과 관련 정보가 제거됩니다. 내 파일은 그대로 남습니다."), {tr("제거"), tr("취소")},
                     guard([this, a](int i) {
                         if (i != 0) return;
                         removing = a["name"].str();
                         log = tr("제거하는 중…");
                         set_busy();
                         ctx->call("pkgs.uninstall_argv", Json::arr({a["source"], a["pkg"], a["scope"].str().empty() ? Json("system") : a["scope"]}),
                                   guard([this](const Json &argv) {
                                       std::vector<std::string> v;
                                       for (auto &x : argv.items()) v.push_back(x.str());
                                       if (v.empty()) v = {"false"};
                                       ctx->spawn("uninstall", v, guard([this](std::string_view line) { log = std::string(line); set_busy(); }),
                                                  guard([this](int rc) { done(rc); }));
                                   }));
                     }), 0, 1);
    }

    void done(int rc) {
        std::string n = removing;
        removing.clear();
        set_busy();
        if (rc == 0) { ctx->toast(n + tr(" 제거됨")); load(); }
        else if (!Ctx::cancelled(rc)) ctx->toast(tr("제거하지 못했습니다"), "g:cross");   // 126/127: the password prompt was cancelled
    }
};
} // namespace
DS_SETTINGS_PAGE("installed", InstalledPage);
} // namespace ds::settings
