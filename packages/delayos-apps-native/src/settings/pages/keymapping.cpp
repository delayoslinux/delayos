// 하는 일: 키 매핑 페이지예요. 키보드와 마우스로 Android 게임을 하는 "게임 컨트롤"의 켜기/끄기, 키 표시, 조준 속도, 게임별 편집.
// 부르는 곳: app.cpp 가 registry id "keymapping" 로 만들어요. 뒷단: sb/gamecontrols.cpp, 설정 파일 ~/.config/delayos/gamecontrols.json.
// Port of qml/pages/KeyMapping.qml.
#include "../s5util.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace s5;

class KeyMappingPage : public Page {
public:
    Json gcs;
    Toggle *enabled = nullptr, *auto_on = nullptr, *show_keys = nullptr;
    Slider *aim = nullptr;
    SettingsRow *r_auto = nullptr, *r_keys = nullptr, *r_aim = nullptr;
    Label *none = nullptr;
    Box *games = nullptr;

    void build(Box *b) override {
        SettingsRow *r0 = nullptr;
        enabled = toggle_row(b, tr("게임 컨트롤"), tr("키보드와 마우스로 Android 게임 플레이"), "g:gamepad", [this](Toggle *, bool on) { set("enabled", on); }, &r0);
        key(r0, "gc-enabled");
        auto_on = toggle_row(b, tr("게임을 열면 켜기"), tr("컨트롤이 있는 게임에서는 자동으로 시작됩니다"), "media-playback-start",
                             [this](Toggle *, bool on) { set("autoOn", on); }, &r_auto);
        show_keys = toggle_row(b, tr("게임 위에 키 표시"), tr("플레이하는 동안 게임 버튼 위에 작은 키 이름을 표시합니다"), "input-keyboard",
                               [this](Toggle *, bool on) { set("showKeys", on); }, &r_keys);
        r_aim = row(b, tr("조준용 마우스 속도"), tr("마우스를 움직일 때 시점이 돌아가는 정도"), "crosshairs");
        key(r_aim, "gc-aim");
        aim = new Slider(0, 1, 0.45f);
        aim->fixed_w = 284;
        aim->released = [this](float v) { set("aimSpeed", v); };
        r_aim->set_control(aim);

        b->add<SectionHeader>(tr("플레이 방법"));
        row(b, tr("컨트롤 켜기 또는 끄기"), tr("Android 게임이 켜져 있을 때 Win+G 또는 F12"), "g:gamepad");
        row(b, tr("메뉴에서 마우스 사용"), tr("Alt를 누르면 마우스가 풀리고, 다시 Alt를 누르면 조준합니다"), "input-mouse");
        row(b, tr("게임 컨트롤 바꾸기"), tr("게임을 연 다음 Win+Shift+G를 누르세요. 버튼을 게임 위로 끌어다 놓고 각각 키를 누르면 됩니다."), "document-edit");

        b->add<SectionHeader>(tr("게임"));
        none = sub_text(b, tr("아직 컨트롤을 만든 게임이 없습니다."));
        games = b->add<Box>(Box::Column, 4);
    }

    void shown() override {
        ctx->call("appsupport.gamecontrols", Json::arr(), guard([this](const Json &r) {
            if (!r.has("error")) { gcs = r; fill(); }
        }));
    }

    // the switch shows the new value at once; the file is saved and the returned value shown again
    void set(const std::string &k, Json v) {
        gcs.set(k, v);
        fill();
        ctx->call("appsupport.set_gamecontrols", Json::arr({k, v}), guard([this](const Json &r) {
            if (!r.has("error")) { gcs = r; fill(); }
        }));
    }

    void fill() {
        bool en = gcs["enabled"].b(true);
        enabled->set_checked(en, false);
        auto_on->set_checked(gcs["autoOn"].b(true), false);
        show_keys->set_checked(gcs["showKeys"].b(true), false);
        aim->set_value(float(gcs.has("aimSpeed") ? gcs["aimSpeed"].d() : 0.45));
        for (auto *r : {r_auto, r_keys, r_aim}) r->set_enabled(en);
        const Json &g = gcs["games"];
        none->set_visible(!g.is_arr() || g.size() == 0);
        games->clear();
        for (size_t k = 0; k < g.size(); k++) {
            const Json &gm = g[k];
            std::string lay = gm["layout"].str();
            std::string sub = lay == "DelayOS 배치" ? tr("DelayOS 배치") : lay == "사용자 배치" ? tr("사용자 배치") : lay.empty() ? tr("사용자 배치") : lay;
            auto *r = row(games, gm["name"].str(), sub, "g:gamepad");
            std::string pkg = gm["package"].str();
            auto *bt = new Button(tr("편집"));
            bt->clicked = [pkg] { sk::detach({"delay-gamecontrols", "--edit", pkg}); };
            r->set_control(bt);
        }
        ctx->window()->request_layout();
    }
};
} // namespace
DS_SETTINGS_PAGE("keymapping", KeyMappingPage);
} // namespace ds::settings
