// 하는 일: 설정 › 시작 프로그램 › 앱 또는 스크립트 추가 페이지예요. 설치된 앱이나 스크립트 파일을 로그인할 때 시작하게 하고, 추가한 것은 뺄 수 있어요.
// 부르는 곳: app.cpp 가 registry id "startupadd" 로 만들어요. 뒷단: sb/autostartadd.cpp. Port of StartupAdd.qml.
#include "../s6ui.h"
#include "ui/edit.h"
#include "ui/portal.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace ds::settings::s6;

class StartupAddPage : public Page {
public:
    Box *addedBox = nullptr, *listBox = nullptr;
    SectionHeader *addedHdr = nullptr;
    TextField *path = nullptr, *search = nullptr;
    Button *addBtn = nullptr;
    Label *count = nullptr;
    Json apps, added;
    std::vector<std::pair<SettingsRow *, size_t>> rows;   // app rows (index into apps)
    std::string busy, filter;
    bool loading = true;

    void build(Box *b) override {
        addedHdr = b->add<SectionHeader>(tr("추가한 항목"));
        addedHdr->set_visible(false);
        addedBox = b->add<Box>(Box::Column, 4);

        b->add<SectionHeader>(tr("스크립트"));
        auto *r = mkrow(b, tr("스크립트 추가"), tr("로그인할 때 실행할 스크립트나 프로그램 파일의 경로"), "application-x-shellscript");
        auto *ctl = new Box(Box::Row, 8);
        path = ctl->add<TextField>(tr("/home/…/script.sh"));
        path->fixed_w = 220;
        path->changed = [this](const std::string &) { upd_add(); };
        path->submitted = [this] { add_script(sk::strip(path->text())); };
        ctl->add<Button>(tr("찾아보기"), [this] { browse(); });
        addBtn = ctl->add<Button>(tr("추가"), [this] { add_script(sk::strip(path->text())); });
        addBtn->variant = Button::Accent;
        r->set_control(ctl);
        upd_add();

        b->add<SectionHeader>(tr("앱"));
        auto *bar = b->add<Box>(Box::Row, 10);
        search = bar->add<TextField>(tr("앱 검색"));
        search->glyph = "search";
        search->fixed_w = 260;
        search->changed = [this](const std::string &t) { filter = sk::lower(t); apply_filter(); };
        bar->add<Spacer>(0, 1);
        count = bar->add<Label>(tr("앱 목록을 불러오는 중…"), 12);
        count->tone = Tone::Secondary;
        count->valign = Align::Center;
        auto *sc = b->add<Scroll>();
        sc->fixed_h = 10 * 62;
        listBox = new Box(Box::Column, 4);
        sc->set_content(listBox);
    }
    void shown() override { load(); }

    void load() {
        ctx->call("autostartadd.apps", Json::arr(), guard([this](const Json &r) {
            loading = false;
            if (r.is_arr() && !(r == apps)) { apps = r; fill_apps(); }
            else apply_filter();
        }));
        load_added();
    }
    void load_added() {
        ctx->call("autostartadd.added", Json::arr(), guard([this](const Json &r) {
            if (!r.is_arr()) return;
            added = r;
            addedBox->clear();
            addedHdr->set_visible(added.size() > 0);
            for (size_t k = 0; k < added.size(); k++) {
                const Json &a = added[k];
                bool script = a["script"].truthy();
                auto *row = mkrow(addedBox, a["name"].str(), script ? a["path"].str() : tr("앱"),
                                  script ? "application-x-shellscript"
                                         : (a["icon"].str().empty() ? "application-x-executable" : a["icon"].str()), Tint::Full);
                std::string file = a["file"].str();
                row->set_control(new Button(tr("제거"), [this, file] {
                    ctx->call("autostartadd.remove", Json::arr({file}), guard([this](const Json &r) {
                        if (!(r["ok"].type() == Json::Bool && r["ok"].b())) ctx->toast(tr("항목을 제거하지 못했습니다"), "g:cross");
                        load();
                    }));
                }));
            }
        }));
    }
    void fill_apps() {
        listBox->clear();
        rows.clear();
        for (size_t k = 0; k < apps.size(); k++) {
            const Json &a = apps[k];
            auto *row = mkrow(listBox, a["name"].str(), a["comment"].str(),
                              a["icon"].str().empty() ? "application-x-executable" : a["icon"].str(), Tint::Full);
            auto *btn = new Button(a["added"].b() ? tr("추가됨") : tr("추가"));
            btn->enabled = !a["added"].b() && busy.empty();
            std::string file = a["file"].str(), name = a["name"].str();
            btn->clicked = [this, file, name] {
                if (!busy.empty()) return;
                busy = file;
                ctx->call("autostartadd.add_app", Json::arr({file}), guard([this, name](const Json &r) { done(r, name); }));
            };
            row->set_control(btn);
            rows.emplace_back(row, k);
        }
        apply_filter();
    }
    bool match(const Json &a) const {
        return filter.empty() || sk::contains(sk::lower(a["name"].str()), filter) || sk::contains(sk::lower(a["id"].str()), filter);
    }
    void apply_filter() {
        int n = 0;
        for (auto &[row, k] : rows) {
            bool m = match(apps[k]);
            row->set_visible(m);
            if (m) n++;
        }
        count->set_text(loading ? tr("앱 목록을 불러오는 중…") : fmt1(tr("%1개 앱"), std::to_string(n)));
        if (listBox) listBox->relayout();
    }
    void upd_add() { addBtn->set_enabled(!sk::strip(path->text()).empty() && busy.empty()); }

    void browse() {
        portal::ChooserOptions o;
        o.title = tr("스크립트 선택");
        o.current_folder = sk::home();
        o.filters = {{tr("스크립트 (*.sh *.bash *.py)"), {"*.sh", "*.bash", "*.py"}}, {tr("모든 파일 (*)"), {"*"}}};
        portal::choose_file(o, guard([this](std::vector<std::string> uris) {
            if (uris.empty()) return;
            std::string p = portal::uri_to_path(uris[0]);
            if (p.empty()) return;
            path->set_text(p);
            add_script(p);
        }));
    }
    void add_script(const std::string &p) {
        if (p.empty() || !busy.empty()) return;
        busy = p;
        upd_add();
        ctx->call("autostartadd.add_script", Json::arr({p}), guard([this, p](const Json &r) { done(r, sk::basename(p)); }));
    }
    void done(const Json &r, const std::string &what) {
        busy.clear();
        if (r["ok"].type() == Json::Bool && r["ok"].b()) ctx->toast(fmt1(tr("%1을(를) 시작 프로그램에 추가했습니다"), what), "g:check");
        else {
            std::string m = r["msg"].str();
            ctx->toast(m == "noexec" ? tr("실행할 수 없는 파일입니다. 실행 권한을 주거나 .sh, .py 스크립트를 고르세요")
                       : m == "missing" ? tr("파일을 찾을 수 없습니다") : tr("시작 프로그램에 추가하지 못했습니다"), "g:cross");
        }
        upd_add();
        load();
    }
};
} // namespace
DS_SETTINGS_PAGE("startupadd", StartupAddPage);
} // namespace ds::settings
