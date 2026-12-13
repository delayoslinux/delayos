// 하는 일: 설정 › 시간 및 언어 › 키보드 단축키 페이지예요. Windows 와 같은 단축키 표를 보여 주고 "단축키 바꾸기"로 보내 줘요.
// 부르는 곳: app.cpp 가 registry id "shortcuts" 로 만들어요. 뒷단 없음. Port of Shortcuts.qml.
#include "../s6ui.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace ds::settings::s6;

struct K { const char *title, *keys, *sub; };
struct Sec { const char *head; std::vector<K> rows; };

class ShortcutsPage : public Page {
public:
    void build(Box *b) override {
        mkrow(b, tr("Windows와 같은 단축키"), tr("Win은 키보드의 Windows 키입니다. 단축키는 아래 [단축키 바꾸기]에서 바꾸거나 끌 수 있습니다."), "input-keyboard");
        const std::vector<Sec> secs = {
            {"기본", {
                {"시작 메뉴", "Win", ""}, {"검색", "Win+S, Win+Q", ""}, {"실행 (명령 입력)", "Win+R", ""}, {"설정", "Win+I", ""},
                {"파일 탐색기", "Win+E", ""}, {"빠른 설정 (제어 센터)", "Win+A", ""}, {"알림", "Win+N", ""}, {"빠른 링크 메뉴", "Win+X", ""},
                {"클립보드 기록", "Win+V", ""}, {"이모지", "Win+. , Win+;", ""}, {"작업 표시줄의 앱 열기 또는 전환", "Win+1 ~ Win+9", ""},
                {"작업 관리자", "Ctrl+Shift+Esc", ""}, {"터미널", "Ctrl+Alt+T", ""}, {"PC 잠금", "Win+L", ""},
                {"잠금, 로그아웃, 다시 시작, 시스템 종료", "Ctrl+Alt+Del", ""}, {"디스플레이 모드 (복제, 확장)", "Win+P", ""}}},
            {"창", {
                {"작업 보기", "Win+Tab", ""}, {"창 전환", "Alt+Tab, Alt+Shift+Tab", ""}, {"창 닫기", "Alt+F4", ""},
                {"화면 왼쪽 또는 오른쪽에 맞추기", "Win+← / →", ""}, {"최대화", "Win+↑", ""}, {"복원, 다시 누르면 최소화", "Win+↓", ""},
                {"다른 모니터로 옮기기", "Win+Shift+← / →", ""}, {"모든 창 최소화, 다시 열기", "Win+M, Win+Shift+M", ""},
                {"다른 창 모두 최소화", "Win+Home", ""}, {"바탕 화면 보기", "Win+D", ""}, {"창 배치 레이아웃 편집", "Win+Z", ""},
                {"항상 위에 표시", "Win+Ctrl+T", ""}, {"돋보기 확대, 축소, 끄기", "Win++, Win+-, Win+Esc", ""}}},
            {"가상 데스크톱", {
                {"새 데스크톱", "Win+Ctrl+D", ""}, {"현재 데스크톱 닫기", "Win+Ctrl+F4", ""}, {"데스크톱 전환", "Win+Ctrl+← / →", ""}}},
            {"캡처와 입력", {
                {"화면 캡처", "Win+Shift+S, PrtScn", ""}, {"전체 화면을 사진 › 스크린샷에 저장", "Win+PrtScn", ""},
                {"한/영 전환", "", ""}}},
            {"게임", {
                {"게임 모드 켜기 또는 끄기", "Win+G", "Android 게임 중에는 게임 컨트롤을 켜거나 끕니다"},
                {"게임 컨트롤 편집", "Win+Shift+G", ""}, {"게임 컨트롤 켜기 또는 끄기 (Android 실행 중)", "F12", ""}}},
        };
        for (auto &s : secs) {
            b->add<SectionHeader>(tr(s.head));
            for (auto &k : s.rows) {
                auto *r = mkrow(b, tr(k.title), *k.sub ? tr(k.sub) : "");
                std::string keys = *k.keys ? k.keys : tr("한/영, 오른쪽 Alt, Win+Space, Ctrl+Space");
                auto *l = new Label(keys, 13);
                l->tone = Tone::Secondary;
                r->set_control(l);
            }
        }
        auto *c = key(mkrow(b, tr("단축키 바꾸기"), tr("키를 바꾸거나 끄고, 명령 단축키를 추가합니다"), "configure-shortcuts"), "k-change");
        c->chevron = true;
        c->clicked = [this] { ctx->navigate("shortcutedit"); };
    }
};
} // namespace
DS_SETTINGS_PAGE("shortcuts", ShortcutsPage);
} // namespace ds::settings
