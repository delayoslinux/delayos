// 하는 일: 시스템 이벤트 알림 페이지예요. 앱마다 펼침 카드가 있고, 이벤트별로 팝업·소리 스위치와 "기본값으로 되돌리기"가 있어요.
// 부르는 곳: app.cpp 가 registry id "notifyevents" 로 만들어요. 뒷단: sb/notifyevents.cpp.
// Port of qml/pages/NotifyEvents.qml.
#include "../s5util.h"
#include <map>

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace s5;

class NotifyEventsPage : public Page {
public:
    struct Card {
        std::string id;
        Expander *ex = nullptr;
        Box *evbox = nullptr;
        Label *loading = nullptr;
        Button *reset = nullptr;
        bool loaded = false;
    };
    Label *loading = nullptr, *none = nullptr;
    Box *list = nullptr;
    std::vector<std::unique_ptr<Card>> cards;

    void build(Box *b) override {
        loading = sub_text(b, tr("목록을 불러오는 중…"));
        none = sub_text(b, tr("시스템 이벤트 알림을 보내는 앱이 없습니다."));
        none->set_visible(false);
        list = b->add<Box>(Box::Column, 4);
    }

    void shown() override { refresh(); }

    void refresh() {
        ctx->call("notifyevents.apps", Json::arr(), guard([this](const Json &r) {
            if (!r.is_arr()) return;
            loading->set_visible(false);
            none->set_visible(r.size() == 0);
            // keep the open cards across a refresh: same ids → same card, only new/removed ones change
            std::vector<std::string> open;
            for (auto &c : cards) if (c->ex && c->ex->head->expanded) open.push_back(c->id);
            list->clear();
            cards.clear();
            for (size_t k = 0; k < r.size(); k++) {
                const Json &a = r[k];
                auto c = std::make_unique<Card>();
                c->id = a["id"].str();
                std::string comment = a["comment"].str();
                std::string icon = a["icon"].str();
                std::string sub = !comment.empty() ? comment : sk::replace_all(tr("이벤트 %1개"), "%1", std::to_string(a["count"].i()));
                bool was_open = std::find(open.begin(), open.end(), c->id) != open.end();
                c->ex = list->add<Expander>(a["name"].str(), sub, icon.empty() ? "notifications" : icon, false);
                Card *cp = c.get();
                cp->loading = sub_text(c->ex->body, tr("불러오는 중…"));
                cp->evbox = c->ex->body->add<Box>(Box::Column, 4);
                cp->reset = c->ex->body->add<Button>(tr("기본값으로 되돌리기"));
                cp->reset->set_visible(false);
                cp->reset->clicked = [this, cp] { reset_app(cp); };
                auto prev = c->ex->head->clicked;
                c->ex->head->clicked = [this, cp, prev] {
                    prev();
                    if (cp->ex->head->expanded) load_events(cp);
                };
                if (was_open) { c->ex->set_open(true); load_events(cp); }
                cards.push_back(std::move(c));
            }
            ctx->window()->request_layout();
        }));
    }

    void load_events(Card *c) {
        std::string id = c->id;
        ctx->call("notifyevents.events", Json::arr({id}), guard([this, id](const Json &r) {
            if (!r.is_arr()) return;
            Card *c = find(id);
            if (!c) return;
            fill(c, r);
        }));
    }

    Card *find(const std::string &id) {
        for (auto &c : cards) if (c->id == id) return c.get();
        return nullptr;
    }

    void fill(Card *c, const Json &evs) {
        c->loaded = true;
        c->loading->set_visible(false);
        c->evbox->clear();
        bool changed = false;
        for (size_t k = 0; k < evs.size(); k++) {
            const Json &e = evs[k];
            if (e["changed"].truthy()) changed = true;
            std::string sub = e["comment"].str();
            if (e["hasSound"].b()) {
                std::string s = sk::replace_all(tr("소리: %1"), "%1", e["soundFile"].str());
                sub = sub.empty() ? s : sub + "  ·  " + s;
            }
            auto *row_ = row(c->evbox, e["name"].str(), sub, "");
            row_->set_card(false);   // QML: flat inside the expander card
            auto *ctl = new Box(Box::Row, 18);
            std::string app = c->id, ev = e["id"].str();
            auto add = [&](const std::string &label, bool on, bool enabled, const char *kind) {
                auto *grp = ctl->add<Box>(Box::Row, 8);
                auto *l = grp->add<Label>(label, 13);
                l->tone = Tone::Secondary;
                l->valign = Align::Center;
                auto *t = grp->add<Toggle>(on);
                t->show_state = false;
                t->set_enabled(enabled);
                std::string kd = kind;
                t->changed = [this, t, app, ev, kd](bool v) { set_ev(t, app, ev, kd, v); };
            };
            add(tr("팝업 표시"), e["popup"].b(), true, "popup");
            add(tr("소리 재생"), e["sound"].b(), e["hasSound"].b(), "sound");
            row_->set_control(ctl);
        }
        c->reset->set_visible(changed);
        ctx->window()->request_layout();
    }

    void set_ev(Toggle *t, const std::string &app, const std::string &ev, const std::string &kind, bool on) {
        ctx->call("notifyevents.set_event", Json::arr({app, ev, kind, on}), guard([this, t, app, on](const Json &r) {
            // the card may have been rebuilt meanwhile: the toggle is only touched through its card
            if (!ok(r)) {
                ctx->toast(r["error"].str() == "noSound" ? tr("이 이벤트에는 소리 파일이 없습니다") : tr("알림 설정을 바꾸지 못했습니다"), "g:cross");
            }
            if (Card *c = find(app)) load_events(c);
            (void)t; (void)on;
        }));
    }

    void reset_app(Card *c) {
        std::string id = c->id;
        ctx->call("notifyevents.reset", Json::arr({id}), guard([this, id](const Json &r) {
            if (r["ok"].truthy()) ctx->toast(tr("기본값으로 되돌렸습니다"));
            else ctx->toast(tr("기본값으로 되돌리지 못했습니다"), "g:cross");
            if (Card *c = find(id)) load_events(c);
        }));
    }
};
} // namespace
DS_SETTINGS_PAGE("notifyevents", NotifyEventsPage);
} // namespace ds::settings
