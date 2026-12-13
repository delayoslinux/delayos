// 하는 일: 색 프로필 페이지예요. 디스플레이마다 색 프로필(사용 안 함 / 모니터 기본 EDID / ICC 파일)을 고르고 ICC 파일을 찾아봐요.
// 부르는 곳: app.cpp 가 registry id "colorprofile" 로 만들어요 (디스플레이의 하위 페이지). 뒷단: sb/iccprof.cpp.
// Port of qml/pages/ColorProfile.qml.
#include "../s5util.h"
#include "ui/portal.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace s5;

class ColorProfilePage : public Page {
public:
    Json outs = Json::arr(), profiles = Json::arr();
    bool loaded = false;
    int sel = 0;
    Label *loading = nullptr;
    SettingsRow *disp_row = nullptr, *src_row = nullptr, *file_row = nullptr;
    Dropdown *disp_dd = nullptr, *src_dd = nullptr, *file_dd = nullptr;
    Button *browse = nullptr;
    static constexpr const char *SRCS[3] = {"sRGB", "EDID", "ICC"};

    void build(Box *b) override {
        loading = sub_text(b, tr("디스플레이 정보를 불러오는 중…"));
        disp_dd = dropdown_row(b, tr("디스플레이"), "", "g:monitor", {""}, 0, [this](int i) { sel = i; fill(); }, 200, &disp_row);
        disp_row->set_visible(false);
        src_dd = dropdown_row(b, tr("색 프로필"), tr("모니터 색을 정확하게 맞추는 방법"), "g:monitor",
                              {tr("사용 안 함"), tr("모니터 기본 (EDID)"), tr("ICC 파일")}, 0, [this](int i) {
                                  const Json &o = cur();
                                  // ICC without a file yet: pick one first
                                  if (std::string(SRCS[i]) == "ICC" && !o["icc"].truthy()) pick_file();
                                  else apply("iccprof.set_source", Json::arr({o["name"].str(), SRCS[i]}));
                              }, 200, &src_row);
        key(src_row, "cp-source");
        file_row = row(b, tr("ICC 프로필 파일"), tr("고른 파일 없음"), "document-open");
        key(file_row, "cp-file");
        auto *ctl = new Box(Box::Row, 8);
        file_dd = ctl->add<Dropdown>(std::vector<std::string>{tr("프로필 선택")}, 0, [this](int i) {
            apply("iccprof.set_profile", Json::arr({cur()["name"].str(), profiles[size_t(i)]["path"].str()}));
        });
        file_dd->fixed_w = 200;
        browse = ctl->add<Button>(tr("찾아보기"));
        browse->clicked = [this] { pick_file(); };
        file_row->set_control(ctl);
        sub_text(b, tr("고른 파일은 내 폴더의 .local/share/icc 에 복사해 둡니다. 모니터 제조사나 보정 장비가 만든 .icc / .icm 파일을 쓰세요."));
    }

    const Json &cur() const { return outs.size() > size_t(sel) ? outs[size_t(sel)] : Json::none(); }

    void shown() override { load(); }

    void load() {
        ctx->call("iccprof.outputs", Json::arr(), guard([this](const Json &r) {
            if (r.has("outputs")) { outs = r["outputs"]; profiles = r["profiles"].is_arr() ? r["profiles"] : Json::arr(); loaded = true; }
            if (size_t(sel) >= outs.size()) sel = 0;
            fill();
        }));
    }

    void fill() {
        loading->set_visible(!loaded);
        disp_row->set_visible(outs.size() > 1);
        if (outs.size() > 1) {
            std::vector<std::string> l;
            for (size_t i = 0; i < outs.size(); i++) l.push_back(std::to_string(i + 1) + ". " + outs[i]["label"].str());
            disp_dd->set_items(l);
            disp_dd->set_current(sel);
        }
        const Json &o = cur();
        bool capable = o.is_obj() && o["capable"].b();
        src_row->set_enabled(capable);
        file_row->set_enabled(capable);
        src_row->set_subtitle(!o.is_obj() || capable ? tr("모니터 색을 정확하게 맞추는 방법") : tr("이 디스플레이는 색 프로필을 지원하지 않습니다"));
        int si = 0;
        for (int i = 0; i < 3; i++) if (o["src"].str() == SRCS[i]) si = i;
        src_dd->set_current(si);
        file_row->set_subtitle(o["icc"].truthy() ? o["iccName"].str() + (o["src"].str() == "ICC" ? "" : tr(" · 사용 중 아님")) : tr("고른 파일 없음"));
        std::vector<std::string> names;
        int ci = -1;
        for (size_t i = 0; i < profiles.size(); i++) {
            names.push_back(profiles[i]["name"].str());
            if (profiles[i]["path"].str() == o["icc"].str()) ci = int(i);
        }
        file_dd->set_visible(profiles.size() > 0);
        if (!names.empty()) {
            if (ci < 0) names.insert(names.begin(), tr("프로필 선택"));
            file_dd->set_items(names);
            file_dd->set_current(ci < 0 ? 0 : ci);
        }
        ctx->window()->request_layout();
    }

    std::string fail_text(const Json &r) {
        if (r["error"].str() == "notIcc") return tr("ICC 색 프로필 파일이 아닙니다");
        if (r["error"].str() == "unsupported") return tr("이 Plasma 버전에서는 이 설정을 쓸 수 없습니다");
        return tr("색 프로필을 바꾸지 못했습니다");
    }

    // after a change the outputs are read again; a refused one goes back with a toast
    void apply(const char *fn, Json args) {
        ctx->call(fn, std::move(args), guard([this](const Json &r) {
            bool good = r["ok"].truthy() && !r.has("error");
            ctx->call("iccprof.outputs", Json::arr(), guard([this, good, r](const Json &q) {
                if (q.has("outputs")) { outs = q["outputs"]; profiles = q["profiles"].is_arr() ? q["profiles"] : Json::arr(); }
                fill();
                if (!good) ctx->toast(fail_text(r), "g:cross");
            }));
        }));
    }

    void pick_file() {
        if (!cur().is_obj()) return;
        portal::ChooserOptions o;
        o.title = tr("색 프로필 파일 선택");
        o.filters = {{tr("ICC 색 프로필 (*.icc *.icm *.ICC *.ICM)"), {"*.icc", "*.icm", "*.ICC", "*.ICM"}}};
        o.current_folder = sk::home() + "/Downloads";
        std::string name = cur()["name"].str();
        portal::choose_file(o, guard([this, name](std::vector<std::string> uris) {
            if (uris.empty()) { fill(); return; }   // cancelled: the pick goes back
            std::string p = portal::uri_to_path(uris[0]);
            if (!p.empty()) apply("iccprof.set_profile", Json::arr({name, p}));
        }));
    }
};
} // namespace
DS_SETTINGS_PAGE("colorprofile", ColorProfilePage);
} // namespace ds::settings
