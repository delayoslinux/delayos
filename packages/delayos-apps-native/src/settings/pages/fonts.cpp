// 하는 일: 설정 › 개인 설정 › 글꼴 페이지예요. 역할별 글꼴과 크기, 부드럽게 표시, 서브픽셀, 힌팅, 글꼴 DPI 를 바꿔요.
// 부르는 곳: app.cpp 가 registry id "fonts" 로 만들어요. 뒷단: sb/looks.cpp (looks.fonts/families/set_font/set_render/set_dpi). Port of Fonts.qml.
#include "../s6ui.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace ds::settings::s6;

struct Role { const char *role, *title, *sub, *icon; };
const Role kRoles[] = {
    {"font", "일반", "창과 앱 대부분의 글자", "g:font"},
    {"fixed", "고정 폭", "터미널과 코드 편집기", "g:terminal"},
    {"smallestReadableFont", "작은 글꼴", "작은 설명 글자", "g:font"},
    {"toolBarFont", "도구 모음", "도구 모음 단추의 글자", "g:font"},
    {"menuFont", "메뉴", "메뉴 항목의 글자", "g:font"},
    {"activeFont", "창 제목", "창 제목 표시줄의 글자", "g:font"},
};
const double kSizes[] = {6, 7, 8, 9, 10, 11, 12, 13, 14, 16, 18, 20, 22, 24};
const int kDpis[] = {0, 96, 120, 144, 168, 192};

std::string numstr(double v) { return v == double(long(v)) ? std::to_string(long(v)) : sk::fmt("%g", v); }

class FontsPage : public Page {
public:
    Json f, fam;
    std::vector<ChoiceDropdown *> fd;
    std::vector<PickDropdown *> sd;
    std::vector<SettingsRow *> rows;
    SettingsRow *r_aa, *r_sp, *r_hint, *r_dpi;
    Toggle *aa;
    PickDropdown *sp, *hint, *dpi;
    bool loading = false;
    std::vector<double> dpivals;

    void build(Box *b) override {
        b->add<SectionHeader>(tr("글꼴"));
        for (size_t n = 0; n < std::size(kRoles); n++) {
            const Role &r = kRoles[n];
            auto *row = key(mkrow(b, tr(r.title), tr(r.sub), r.icon), std::string("f-") + r.role);
            auto *ctl = new Box(Box::Row, 8);
            std::string role = r.role;
            auto *fdd = new ChoiceDropdown(tr(r.title), guard([this, role](int i) {
                if (!loading) apply("looks.set_font", Json::arr({role, famlist(role)[size_t(i)], sizeof_(role)}));
            }));
            fdd->fixed_w = 200;
            ctl->adopt(fdd);
            auto *sdd = new PickDropdown({}, -1, guard([this, role](int i) {
                if (!loading) apply("looks.set_font", Json::arr({role, famof(role), sizelist(role)[size_t(i)]}));
            }));
            sdd->fixed_w = 76;
            ctl->adopt(sdd);
            row->set_control(ctl);
            fd.push_back(fdd);
            sd.push_back(sdd);
            rows.push_back(row);
        }
        b->add<SectionHeader>(tr("글꼴 표시"));
        r_aa = key(mkrow(b, tr("글꼴 부드럽게 표시"), tr("글자 가장자리를 매끄럽게 그립니다"), "g:font"), "f-aa");
        aa = tog_row(r_aa, true, guard([this](bool on) { if (!loading) apply("looks.set_render", Json::arr({"antialias", on})); }));
        r_sp = key(mkrow(b, tr("서브픽셀 렌더링"), tr("LCD 화면에서 글자를 더 선명하게 그립니다"), "g:monitor"), "f-subpixel");
        sp = dd_row(r_sp, {tr("사용 안 함"), "RGB", "BGR"}, 0, guard([this](int i) {
            static const char *v[] = {"none", "rgb", "bgr"};
            if (!loading) apply("looks.set_render", Json::arr({"subpixel", v[i]}));
        }));
        r_hint = key(mkrow(b, tr("힌팅"), tr("글자를 화면 픽셀에 맞추는 정도"), "g:font"), "f-hinting");
        hint = dd_row(r_hint, {tr("없음"), tr("약하게"), tr("보통"), tr("강하게")}, 1, guard([this](int i) {
            static const char *v[] = {"none", "slight", "medium", "full"};
            if (!loading) apply("looks.set_render", Json::arr({"hinting", v[i]}));
        }));
        r_dpi = key(mkrow(b, tr("글꼴 DPI 고정"), tr("다시 로그인하면 적용됩니다. 화면 전체 크기는 디스플레이의 배율에서 바꾸세요"), "g:monitor"), "f-dpi");
        dpi = dd_row(r_dpi, {}, 0, guard([this](int i) {
            if (!loading && i >= 0 && i < int(dpivals.size())) apply("looks.set_dpi", Json::arr({long(dpivals[size_t(i)])}));
        }));
    }
    void shown() override {
        load();
        if (!fam["all"].size())
            ctx->call("looks.families", Json::arr(), guard([this](const Json &r) { if (!r.has("error") && r.has("all")) { fam = r; fill(); } }));
    }
    void load() {
        ctx->call("looks.fonts", Json::arr(), guard([this](const Json &r) { if (!r.has("error")) { f = r; fill(); } }));
    }
    std::string famof(const std::string &role) const { return f[role]["family"].str(); }
    double sizeof_(const std::string &role) const { return f[role].has("size") ? f[role]["size"].d() : 10; }
    std::vector<std::string> famlist(const std::string &role) const {
        std::vector<std::string> base;
        const Json &src = role == "fixed" ? fam["mono"] : fam["all"];
        for (size_t k = 0; k < src.size(); k++) base.push_back(src[k].str());
        std::string c = famof(role);
        if (!c.empty() && std::find(base.begin(), base.end(), c) == base.end()) base.insert(base.begin(), c);
        return base;
    }
    std::vector<double> sizelist(const std::string &role) const {
        std::vector<double> l(std::begin(kSizes), std::end(kSizes));
        double c = sizeof_(role);
        if (std::find(l.begin(), l.end(), c) == l.end()) { l.push_back(c); std::sort(l.begin(), l.end()); }
        return l;
    }
    void fill() {
        loading = true;
        for (size_t n = 0; n < std::size(kRoles); n++) {
            std::string role = kRoles[n].role;
            auto fl = famlist(role);
            int fi = int(std::find(fl.begin(), fl.end(), famof(role)) - fl.begin());
            fd[n]->assign(fl, fi < int(fl.size()) ? fi : 0);
            auto sl = sizelist(role);
            std::vector<std::string> names;
            for (double s : sl) names.push_back(numstr(s));
            int si = int(std::find(sl.begin(), sl.end(), sizeof_(role)) - sl.begin());
            dd_set(sd[n], names, si < int(sl.size()) ? si : 0);
        }
        bool a = !(f["antialias"].type() == Json::Bool && !f["antialias"].b());
        aa->set_checked(a, false);
        r_sp->set_enabled(a);
        r_hint->set_enabled(a);
        std::string s = f["subpixel"].truthy() ? f["subpixel"].str() : "none", h = f["hinting"].truthy() ? f["hinting"].str() : "slight";
        sp->set_current(s == "rgb" ? 1 : s == "bgr" ? 2 : 0);
        hint->set_current(h == "none" ? 0 : h == "medium" ? 2 : h == "full" ? 3 : 1);
        dpivals.assign(std::begin(kDpis), std::end(kDpis));
        double cd = f["dpi"].d();
        if (cd && std::find(dpivals.begin(), dpivals.end(), cd) == dpivals.end()) dpivals.push_back(cd);
        std::vector<std::string> dn;
        for (double v : dpivals) dn.push_back(v == 0 ? tr("끔") : numstr(v) + " DPI");
        dd_set(dpi, dn, int(std::find(dpivals.begin(), dpivals.end(), cd) - dpivals.begin()) % int(dpivals.size()));
        loading = false;
    }
    void apply(const char *fn, Json args) {
        ctx->call(fn, std::move(args), guard([this](const Json &r) {
            if (!r.has("error") && r["ok"].type() == Json::Bool && r["ok"].b()) { load(); return; }
            load();   // controls go back to what is stored
            ctx->toast(tr("글꼴 설정을 바꾸지 못했습니다"), "g:cross");
        }));
    }
};
} // namespace
DS_SETTINGS_PAGE("fonts", FontsPage);
} // namespace ds::settings
