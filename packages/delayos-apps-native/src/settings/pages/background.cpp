// 하는 일: 설정 › 개인 설정 › 배경 페이지예요. 큰 미리 보기, DelayOS 배경 화면 고르기, "내 사진 사용"으로 사진 폴더의 이미지 고르기.
// 부르는 곳: app.cpp 가 registry id "background" 로 만들어요. 뒷단: sb/appearance.cpp (wallpapers, set_wallpaper). Port of Background.qml.
#include "../s6appear.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace ds::settings::s6;

class BackgroundPage : public Page {
public:
    Look look;
    PreviewThumb *prev = nullptr;
    WallGrid *grid = nullptr;

    void build(Box *b) override {
        prev = b->add<PreviewThumb>(354, 219);
        prev->halign = Align::Start;
        b->add<Spacer>(20, 0);
        // 사진 선택: a closed expander whose header icon is tinted like the QML (Expander has no tinted icon)
        auto *exb = b->add<Box>(Box::Column, 2);
        auto *head = mkrow(exb, tr("사진 선택"), tr("DelayOS 배경 화면. 다크 모드에서는 밤 버전이 있으면 그것을 사용합니다."), "insert-image");
        head->expandable = true;
        auto *body_card = exb->add<CardBox>(Box::Column, 8);
        body_card->padding(16);
        body_card->set_visible(false);
        head->clicked = [head, body_card, exb] { head->expanded = !head->expanded; body_card->set_visible(head->expanded); head->update(); exb->relayout(); };
        grid = body_card->add<WallGrid>();
        grid->picked = [this](const std::string &id) { choose(id); };
        b->add<Spacer>(6, 0);
        auto *own = mkrow(b, tr("내 사진 사용"), tr("사진 폴더에서 이미지를 골라 배경으로 사용합니다"), "folder-pictures");
        own->set_control(new Button(tr("찾아보기"), [this] {
            pick_image(this, [this](const std::string &path) {
                ctx->call("appearance.set_wallpaper", Json::arr({path}), guard([this](const Json &r) {
                    load();
                    if (r["ok"].truthy()) ctx->toast(tr("배경을 변경했습니다"));
                    else ctx->toast(tr("배경을 바꾸지 못했습니다"), "g:cross");
                }));
            });
        }));
    }
    void shown() override { load(); }
    void hidden() override { wall_cache_trim(); }
    void load() { load_look(this, &look, [this] { fill(); }); }
    void fill() {
        bool dark = theme::get().dark;
        Json cur = look.cur();
        prev->wallpaper = Look::thumb(cur, dark);
        prev->dark = dark;
        prev->taskbar = look.taskbar();
        prev->update();
        grid->walls = look.walls;
        grid->dark = dark;
        grid->selected_id = cur.is_null() ? std::string() : cur["id"].str();
        grid->relayout();
        grid->update();
    }
    // the selection shows first; the backend applies it; a refusal reads the state again
    void choose(const std::string &id) {
        look.st.set("wallpaper", Json(id));
        fill();
        ctx->call("appearance.set_wallpaper", Json::arr({id}), guard([this](const Json &r) {
            if (r["ok"].truthy()) ctx->toast(tr("배경을 변경했습니다"));
            else { ctx->toast(tr("배경을 바꾸지 못했습니다"), "g:cross"); load(); }
        }));
    }
};
} // namespace
DS_SETTINGS_PAGE("background", BackgroundPage);
} // namespace ds::settings
