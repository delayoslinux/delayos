// 하는 일: 고급 소리 설정 페이지예요. 100% 넘는 볼륨, 시스템 소리, 소리 카드별 프로필·장치 볼륨·포트, 앱 볼륨.
// 부르는 곳: app.cpp 가 registry id "soundadv" 로 만들어요. 뒷단: sb/soundadv.cpp, sb/sound.cpp.
// Port of qml/pages/SoundAdvanced.qml.
#include "../s5util.h"
#include "core/loop.h"
#include <chrono>
#include <map>

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace s5;

long long now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

class SoundAdvPage : public Page {
public:
    Json st, apps;
    std::map<std::string, float> vols;           // "kind:name" -> volume; a new reading only replaces these (rows stay)
    bool loaded = false, apps_read = false;
    long long app_touched = 0;
    int timer = -1;
    Toggle *raise = nullptr, *fb = nullptr, *ev = nullptr;
    SettingsRow *ev_vol_row = nullptr;
    Slider *ev_sl = nullptr;
    Label *ev_text = nullptr, *none_dev = nullptr, *none_app = nullptr;
    Box *dev_box = nullptr, *app_list = nullptr;
    std::string shape;                           // the state without volumes: same shape → the rows stay
    std::map<std::string, bool> busy;
    std::map<std::string, std::pair<std::string, Json>> next;

    ~SoundAdvPage() override { if (timer >= 0) Loop::get().cancel(timer); }
    float vmax() const { return st["raise"].b() ? 1.5f : 1.0f; }

    void build(Box *b) override {
        b->add<SectionHeader>(tr("볼륨"));
        raise = toggle_row(b, tr("100% 넘는 볼륨 허용"), tr("소리를 최대 150%까지 키울 수 있습니다. 소리가 찌그러질 수 있습니다"), "audio-volume-high",
                           [this](Toggle *, bool on) { apply("soundadv.set_raise", Json::arr({on}), ""); });
        fb = toggle_row(b, tr("볼륨을 바꿀 때 소리 재생"), "", "g:speaker",
                        [this](Toggle *, bool on) { apply("soundadv.set_feedback", Json::arr({on}), ""); });
        // 시스템 소리 (알림, 경고 같은 이벤트 소리)
        b->add<SectionHeader>(tr("시스템 소리"));
        ev = toggle_row(b, tr("시스템 소리 재생"), tr("알림, 경고, 로그인 같은 이벤트 소리"), "preferences-desktop-notification-bell",
                        [this](Toggle *, bool on) { apply("soundadv.set_event", Json::arr({nullptr, !on}), ""); });
        ev_vol_row = row(b, tr("시스템 소리 볼륨"), "", "audio-volume-medium");
        auto *eb = new Box(Box::Row, 14);
        ev_text = eb->add<Label>("", 13);
        ev_text->fixed_w = 26; ev_text->text_align = Align::End; ev_text->valign = Align::Center;
        ev_sl = eb->add<Slider>(0, 1, 0);
        ev_sl->valign = Align::Center;
        ev_sl->changed = [this](float v) { ev_text->set_text(std::to_string(int(std::lround(v * 100)))); set_vol("event", "soundadv.set_event", Json::arr({v, nullptr})); };
        ev_sl->released = [this](float v) { set_vol("event", "soundadv.set_event", Json::arr({v, nullptr})); };
        ev_vol_row->set_control(eb);

        none_dev = sub_text(b, tr("소리 장치를 찾지 못했습니다."));
        none_dev->set_visible(false);
        dev_box = b->add<Box>(Box::Column, 4);

        b->add<SectionHeader>(tr("앱 볼륨"));
        none_app = sub_text(b, tr("지금 소리를 내는 앱이 없습니다."));
        none_app->set_visible(false);
        app_list = b->add<Box>(Box::Column, 4);
    }

    void shown() override { load(); load_apps(true); arm(); }
    void hidden() override { if (timer >= 0) { Loop::get().cancel(timer); timer = -1; } }
    void arm() {
        if (timer >= 0) Loop::get().cancel(timer);
        timer = Loop::get().after(3000, guard([this] { timer = -1; load_apps(false); arm(); }));
    }

    // an action that did not save: toast, the control shows the real state again (load)
    void apply(const char *fn, Json args, const std::string &msg) {
        ctx->call(fn, std::move(args), guard([this, msg](const Json &r) {
            if (r.has("error") || !r["ok"].truthy()) ctx->toast(msg.empty() ? tr("설정을 바꾸지 못했습니다") : msg, "g:cross");
            load();
        }));
    }

    // volume while dragging: one call at a time per slider, the newest value next
    void set_vol(const std::string &k, const std::string &fn, Json args) {
        if (busy[k]) { next[k] = {fn, std::move(args)}; return; }
        busy[k] = true;
        if (sk::starts(k, "app")) app_touched = now_ms();
        ctx->call(fn, std::move(args), guard([this, k](const Json &) {
            busy[k] = false;
            auto it = next.find(k);
            if (it != next.end()) { auto n = std::move(it->second); next.erase(it); set_vol(k, n.first, std::move(n.second)); }
        }));
    }

    static std::string vkey(const Json &d) { return d["kind"].str() + ":" + d["name"].str(); }

    void load() {
        ctx->call("soundadv.state", Json::arr(), guard([this](const Json &r) {
            if (r.has("error") || !r.has("cards")) return;
            // volumes only replace the map; the rows are rebuilt only when the devices change
            vols.clear();
            Json copy = r;
            auto zero = [&](Json &list) {
                for (auto &d : list.items()) { vols[vkey(d)] = float(d["volume"].d()); d.set("volume", 0); }
            };
            for (auto &c : copy.find("cards")->items()) zero(*c.find("devices"));
            zero(*copy.find("other"));
            std::string sh = copy.dump();
            bool rebuild = !loaded || sh != shape;
            shape = sh;
            st = copy;
            loaded = true;
            fill_top();
            if (rebuild) fill_devices();
            else update_sliders();
        }));
    }

    void fill_top() {
        raise->set_checked(st["raise"].b(), false);
        fb->set_checked(st["feedback"].b(true), false);
        const Json &e = st["event"];
        bool muted = e["mute"].b();
        ev->set_checked(!muted, false);
        ev_vol_row->set_enabled(!muted);
        float v = std::min(1.0, e["volume"].d(1));
        ev_sl->set_value(v);
        ev_text->set_text(std::to_string(int(std::lround(v * 100))));
    }

    void set_slider(Slider *sl, Label *txt, const std::string &k) {
        float v = vols.count(k) ? vols[k] : 0;
        sl->to = std::max(vmax(), v);
        sl->set_value(v);
        txt->set_text(std::to_string(int(std::lround(v * 100))));
    }
    std::vector<std::tuple<Slider *, Label *, std::string>> dev_sliders;
    void update_sliders() { for (auto &[sl, t, k] : dev_sliders) set_slider(sl, t, k); }

    void device_rows(Box *box, const Json &d) {
        bool sink = d["kind"].str() == "sink";
        auto *r = row(box, d["desc"].str(), sink ? tr("출력") : tr("입력"), sink ? "g:speaker" : "audio-input-microphone");
        auto *ctl = new Box(Box::Row, 14);
        auto *txt = ctl->add<Label>("", 13);
        txt->fixed_w = 30; txt->text_align = Align::End; txt->valign = Align::Center;
        auto *sl = ctl->add<Slider>(0, 1, 0);
        sl->valign = Align::Center;
        std::string kind = d["kind"].str(), name = d["name"].str(), k = vkey(d);
        sl->changed = [this, txt, kind, name, k](float v) {
            txt->set_text(std::to_string(int(std::lround(v * 100))));
            set_vol(k, "soundadv.set_volume", Json::arr({kind, name, v}));
        };
        sl->released = [this, kind, name, k](float v) { vols[k] = v; set_vol(k, "soundadv.set_volume", Json::arr({kind, name, v})); };
        r->set_control(ctl);
        dev_sliders.push_back({sl, txt, k});
        set_slider(sl, txt, k);
        const Json &ports = d["ports"];
        if (ports.size() > 1) {
            std::vector<std::string> items, names;
            int cur = 0;
            for (size_t i = 0; i < ports.size(); i++) {
                items.push_back(ports[i]["off"].truthy() ? arg(tr("%1 (연결 안 됨)"), ports[i]["desc"].str()) : ports[i]["desc"].str());
                names.push_back(ports[i]["name"].str());
                if (ports[i]["name"].str() == d["port"].str()) cur = int(i);
            }
            dropdown_row(box, tr("포트"), tr("스피커, 헤드폰, 라인 출력처럼 소리가 나가거나 들어오는 단자"), "audio-card", items, cur,
                         [this, kind, name, names](int i) { apply("soundadv.set_port", Json::arr({kind, name, names[size_t(i)]}), tr("포트를 바꾸지 못했습니다")); }, 240);
        }
    }

    void fill_devices() {
        dev_box->clear();
        dev_sliders.clear();
        none_dev->set_visible(st["cards"].size() == 0 && st["other"].size() == 0);
        // one block per sound card (profile, then each output / input with its port and volume)
        for (size_t c = 0; c < st["cards"].size(); c++) {
            const Json &card = st["cards"][c];
            auto *blk = dev_box->add<Box>(Box::Column, 4);
            blk->add<SectionHeader>(card["desc"].str());
            const Json &profs = card["profiles"];
            if (profs.size() > 1) {
                std::vector<std::string> items, names;
                int cur = 0;
                for (size_t i = 0; i < profs.size(); i++) {
                    items.push_back(profs[i]["desc"].str());
                    names.push_back(profs[i]["name"].str());
                    if (profs[i]["name"].str() == card["active"].str()) cur = int(i);
                }
                std::string cn = card["name"].str();
                dropdown_row(blk, tr("프로필"), tr("스테레오, 서라운드, HDMI, 헤드셋 같은 사용 방식"), "audio-card", items, cur,
                             [this, cn, names](int i) { apply("sound.set_profile", Json::arr({cn, names[size_t(i)]}), tr("프로필을 바꾸지 못했습니다")); }, 260);
            }
            for (size_t i = 0; i < card["devices"].size(); i++) device_rows(blk, card["devices"][i]);
        }
        if (st["other"].size() > 0) {
            auto *blk = dev_box->add<Box>(Box::Column, 4);
            blk->add<SectionHeader>(tr("기타 장치"));
            for (size_t i = 0; i < st["other"].size(); i++) device_rows(blk, st["other"][i]);
        }
        ctx->window()->request_layout();
    }

    void load_apps(bool force) {
        if (!force && now_ms() - app_touched < 4000) return;
        ctx->call("sound.apps", Json::arr(), guard([this](const Json &r) {
            if (!r.is_arr()) return;
            apps_read = true;
            if (apps.is_arr() && r.dump() == apps.dump()) return;
            apps = r;
            fill_apps();
        }));
    }
    void fill_apps() {
        none_app->set_visible(apps_read && apps.size() == 0);
        app_list->clear();
        for (size_t k = 0; k < apps.size(); k++) {
            const Json &a = apps[k];
            std::string icon = a["icon"].str(), media = a["media"].str(), name = a["name"].str(), id = a["id"].str();
            auto *r = row(app_list, name, media != name ? media : "", icon.empty() ? "g:speaker" : icon);
            auto *ctl = new Box(Box::Row, 10);
            bool muted = a["mute"].b();
            auto *bt = ctl->add<Button>(muted ? tr("음소거 해제") : tr("음소거"));
            bt->glyph = muted ? "volume-x" : "volume-2";
            bt->valign = Align::Center;
            bt->clicked = [this, id, muted] {
                app_touched = 0;
                ctx->call("sound.set_app_mute", Json::arr({id, !muted}), guard([this](const Json &rr) {
                    if (!ok(rr)) ctx->toast(tr("음소거를 바꾸지 못했습니다"), "g:cross");
                    load_apps(true);
                }));
            };
            auto *txt = ctl->add<Label>(std::to_string(int(std::lround(a["volume"].d() * 100))), 13);
            txt->fixed_w = 30; txt->text_align = Align::End; txt->valign = Align::Center;
            auto *sl = ctl->add<Slider>(0, float(std::max<double>(vmax(), a["volume"].d())), float(a["volume"].d()));
            sl->valign = Align::Center;
            sl->changed = [this, id, txt](float v) { txt->set_text(std::to_string(int(std::lround(v * 100)))); set_vol("app" + id, "sound.set_app_volume", Json::arr({id, v})); };
            sl->released = [this, id](float v) { set_vol("app" + id, "sound.set_app_volume", Json::arr({id, v})); };
            r->set_control(ctl);
        }
        ctx->window()->request_layout();
    }
};
} // namespace
DS_SETTINGS_PAGE("soundadv", SoundAdvPage);
} // namespace ds::settings
