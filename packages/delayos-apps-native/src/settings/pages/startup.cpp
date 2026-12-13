// 하는 일: 설정 › 앱 › 시작 프로그램 페이지예요. 로그인할 때 자동으로 켜지는 앱을 보여 주고 켜거나 꺼요.
// 부르는 곳: app.cpp 가 registry id "startup" 으로 만들어요. 뒷단: sb/defaultapps.cpp (pkgs.startup, pkgs.set_startup). Port of Startup.qml.
#include "../s6ui.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace ds::settings::s6;

class StartupPage : public Page {
public:
    Box *list = nullptr;
    void build(Box *b) override {
        auto *l = b->add<Label>(tr("로그인할 때 자동으로 시작되는 앱입니다. 끄면 PC가 더 빨리 시작됩니다."), 13);
        l->tone = Tone::Secondary;
        l->wrap = true;
        list = b->add<Box>(Box::Column, 4);
        auto *a = mkrow(b, tr("앱 또는 스크립트 추가"), "", "list-add");
        a->chevron = true;
        a->clicked = [this] { ctx->navigate("startupadd"); };
    }
    void shown() override {
        ctx->call("pkgs.startup", Json::arr(), guard([this](const Json &r) {
            if (!r.is_arr()) return;
            list->clear();
            for (size_t k = 0; k < r.size(); k++) {
                const Json &it = r[k];
                auto *row = mkrow(list, it["name"].str(), it["comment"].str(),
                                  it["icon"].str().empty() ? "application-x-executable" : it["icon"].str(), Tint::Full);
                std::string file = it["file"].str();
                tog_row(row, it["enabled"].b(), [this, file](bool on) {
                    ctx->call("pkgs.set_startup", Json::arr({file, on}));
                });
            }
        }));
    }
};
} // namespace
DS_SETTINGS_PAGE("startup", StartupPage);
} // namespace ds::settings
