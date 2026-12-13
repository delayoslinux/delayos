// 하는 일: 설정 › 앱 › 기본 앱 페이지예요. 기본 웹 브라우저를 고르고, 파일 형식별 기본 앱·Windows·Android 설정으로 보내 줘요.
// 부르는 곳: app.cpp 가 registry id "defaultapps" 로 만들어요. 뒷단: sb/defaultapps.cpp (pkgs.defaults, pkgs.set_browser). Port of DefaultApps.qml.
#include "../s6ui.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace ds::settings::s6;

class DefaultAppsPage : public Page {
public:
    SettingsRow *web = nullptr;
    PickDropdown *dd = nullptr;
    Json d;

    void build(Box *b) override {
        web = mkrow(b, tr("웹 브라우저"), tr("링크와 웹 페이지를 여는 앱"), "g:web");
        dd = dd_row(web, {}, -1, guard([this](int i) { choose(i); }));
        dd->placeholder = tr("선택 안 됨");
        auto *a = mkrow(b, tr("파일 형식별 기본 앱"), tr("이메일, 음악, 동영상, 사진, 문서 등"), "starred-symbolic");
        a->chevron = true; a->clicked = [this] { ctx->navigate("filetypes"); };
        auto *w = mkrow(b, tr("Windows 프로그램 (.exe, .msi)"), tr("딜레이엔진으로 엽니다"), "window-duplicate");
        w->chevron = true; w->clicked = [this] { ctx->navigate("appsupport", "windows"); };
        auto *p = mkrow(b, tr("Android 앱 (.apk)"), tr("Android 앱 지원으로 설치합니다"), "g:apk");
        p->chevron = true; p->clicked = [this] { ctx->navigate("appsupport", "android"); };
    }
    void shown() override { refresh(); }

    void refresh() {
        ctx->call("pkgs.defaults", Json::arr(), guard([this](const Json &r) {
            if (r.is_null() || r.has("error")) return;
            d = r;
            std::vector<std::string> names;
            int cur = -1;
            for (size_t k = 0; k < d["browsers"].size(); k++) {
                names.push_back(d["browsers"][k]["name"].str());
                if (d["browsers"][k]["id"].str() == d["browser"].str()) cur = int(k);
            }
            web->set_subtitle(names.empty() ? tr("설치된 웹 브라우저가 없습니다. 딜레이스토어에서 설치하세요.") : tr("링크와 웹 페이지를 여는 앱"));
            dd_set(dd, names, cur);
        }));
    }
    void choose(int i) {
        if (i < 0 || i >= int(d["browsers"].size())) return;
        ctx->call("pkgs.set_browser", Json::arr({d["browsers"][size_t(i)]["id"].str()}), guard([this](const Json &r) {
            if (r["ok"].b()) ctx->toast(tr("기본 브라우저를 바꿨습니다"));
            else ctx->toast(tr("기본 브라우저를 바꾸지 못했습니다"), "g:cross");
            refresh();
        }));
    }
};
} // namespace
DS_SETTINGS_PAGE("defaultapps", DefaultAppsPage);
} // namespace ds::settings
