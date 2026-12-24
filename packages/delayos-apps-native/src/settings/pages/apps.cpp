// 하는 일: 설정 › 앱 페이지예요. 설치된 앱, 기본 앱, 시작 프로그램, 키 매핑, 스토어, 앱 호환성으로 가는 목록.
// 부르는 곳: app.cpp 가 registry id "apps" 로 만들어요. Port of Apps.qml.
#include "../widgets.h"
#include "../s5util.h"

namespace ds::settings {
namespace {
using namespace ds::ui;

class AppsPage : public Page {
public:
    void build(Box *b) override {
        auto row = [&](const char *icon, const char *title, const char *sub, std::function<void()> f) {
            std::string ic = icon;
            auto *r = b->add<SettingsRow>(tr(title), tr(sub), sk::starts(ic, "g:") ? ic.substr(2) : std::string());
            r->set_card(true);
            r->set_subtitle_lines(2);
            if (!sk::starts(ic, "g:")) r->tile_icon = s5::tint_name(ic);   // N15: the icon chip of the System page rows
            r->chevron = true;
            r->clicked = std::move(f);
        };
        row("view-list-icons", "설치된 앱", "앱 제거, 크기 및 출처 확인", [this] { ctx->navigate("installed"); });
        row("starred-symbolic", "기본 앱", "웹 브라우저 및 파일 형식별 기본 앱", [this] { ctx->navigate("defaultapps"); });
        row("system-run", "시작 프로그램", "로그인할 때 자동으로 시작되는 앱", [this] { ctx->navigate("startup"); });
        row("input-keyboard", "키 매핑", "키보드와 마우스로 Android 게임 플레이", [this] { ctx->navigate("keymapping"); });
        b->add<SectionHeader>(tr("앱 더 받기"));
        row("g:bag", "딜레이스토어", "Flathub와 공식 저장소의 앱을 찾아 설치합니다", [] { sk::detach({"delay-store"}); });
        row("window-duplicate", "앱 호환성", "Windows 프로그램, Android 앱 실행", [this] { ctx->navigate("appsupport"); });
    }
};
} // namespace
DS_SETTINGS_PAGE("apps", AppsPage);
} // namespace ds::settings
