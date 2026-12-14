// 하는 일: 알림 페이지예요. 방해 금지, 알림 소리, 중요도가 낮은 알림 같은 스위치와 앱별 알림 스위치를 보여 주고 바꿔요.
// 부르는 곳: app.cpp 가 registry id "notifications" 로 만들어요. 뒷단: sb/notify.cpp (system.notifications …).
// Port of qml/pages/Notifications.qml (plasmanotifyrc).
#include "../s5util.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace s5;

class NotificationsPage : public Page {
public:
    Toggle *dnd = nullptr, *fullscreen = nullptr, *popups = nullptr, *low = nullptr, *sounds = nullptr, *badges = nullptr;
    Box *list = nullptr;
    Label *none = nullptr;
    bool apps_read = false;

    void build(Box *b) override {
        SettingsRow *dr = nullptr;
        dnd = toggle_row(b, tr("방해 금지"), tr("알림이 표시되지 않고 제어 센터에만 쌓입니다"), "notifications-disabled",
                         [this](Toggle *, bool on) { ctx->call("system.set_dnd", Json::arr({on}), guard([this](const Json &r) { saved(r); })); }, &dr);
        key(dr, "n-dnd");
        fullscreen = setter(b, "fullscreen", tr("전체 화면일 때 알림 숨기기"), tr("게임이나 동영상을 전체 화면으로 볼 때는 알림을 띄우지 않고, 끝나면 한 번에 알려 줍니다"), "input-gaming");
        popups = setter(b, "popups", tr("방해 금지 중에도 중요한 알림 표시"), tr("경고나 배터리 부족 같은 알림"), "g:shield");
        low = setter(b, "lowPriority", tr("중요도가 낮은 알림 표시"), tr("음악 재생이나 다운로드 완료 같은 알림도 화면에 띄웁니다"), "notifications");
        sounds = setter(b, "sounds", tr("알림 소리"), "", "audio-volume-high");
        badges = setter(b, "badges", tr("독에 읽지 않은 알림 수 표시"), "", "g:chat");
        key(b->add<SectionHeader>(tr("앱 및 다른 보낸 사람의 알림")), "n-apps");
        none = sub_text(b, tr("알림을 보내는 앱이 아직 없습니다."));
        none->set_visible(false);
        list = b->add<Box>(Box::Column, 4);
        auto *ev = row(b, tr("시스템 이벤트 알림"), tr("배터리 부족, 장치 연결 같은 시스템 알림의 소리와 동작"), "configure");
        ev->chevron = true;
        ev->clicked = [this] { ctx->navigate("notifyevents"); };
    }

    // a switch that could not be written says so and shows the real value again (was: always taken as done)
    void saved(const Json &r) {
        if (!ok(r)) { ctx->toast(tr("알림 설정을 바꾸지 못했습니다"), "g:cross"); refresh(); }
    }

    Toggle *setter(Box *b, const char *k, const std::string &title, const std::string &sub, const std::string &icon) {
        std::string key_ = k;
        return toggle_row(b, title, sub, icon, [this, key_](Toggle *, bool on) {
            ctx->call("system.set_notify", Json::arr({key_, on}), guard([this](const Json &r) { saved(r); }));
        });
    }

    void shown() override { refresh(); }

    void refresh() {
        ctx->call("system.notifications", Json::arr(), guard([this](const Json &r) {
            if (r.has("error")) return;
            dnd->set_checked(r["dnd"].b(), false);
            fullscreen->set_checked(r["fullscreen"].b(), false);
            popups->set_checked(r["popups"].b(), false);
            low->set_checked(r["lowPriority"].b(), false);
            sounds->set_checked(r["sounds"].b(), false);
            badges->set_checked(r["badges"].b(), false);
        }));
        load_apps();
    }

    // every app that sends notifications, one switch each (plasmanotifyrc [Applications][<app>])
    void load_apps() {
        ctx->call("system.notify_apps", Json::arr(), guard([this](const Json &r) {
            if (!r.is_arr()) return;
            apps_read = true;
            none->set_visible(r.size() == 0);
            list->clear();
            for (size_t k = 0; k < r.size(); k++) {
                const Json &a = r[k];
                bool on = a["on"].b();
                std::string icon = a["icon"].str();
                auto *row_ = row(list, a["name"].str(), on ? "" : tr("꺼짐 · 이 앱의 알림은 표시되지도, 기록에 남지도 않습니다"),
                                 icon.empty() ? "notifications" : icon);
                row_->tile_icon.clear(); row_->icon = icon.empty() ? "notifications" : icon;   // an app's own icon stays in colour (tinted it is a blob)
                auto *t = new Toggle(on);
                std::string id = a["id"].str();
                t->changed = [this, id](bool v) {
                    ctx->call("system.set_app_notify", Json::arr({id, "on", v}), guard([this](const Json &rr) {
                        if (!ok(rr)) ctx->toast(tr("알림 설정을 바꾸지 못했습니다"), "g:cross");
                        load_apps();
                    }));
                };
                row_->set_control(t);
            }
            ctx->window()->request_layout();
        }));
    }
};
} // namespace
DS_SETTINGS_PAGE("notifications", NotificationsPage);
} // namespace ds::settings
