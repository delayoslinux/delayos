// 하는 일: 소리 페이지예요. 출력/입력 장치 고르기, 볼륨, 음소거, 앱별 볼륨(3초마다 다시 읽어요), 장치 프로필.
// 부르는 곳: app.cpp 가 registry id "sound" 로 만들어요. 뒷단: sb/sound.cpp (pactl, PipeWire).
// Port of qml/pages/Sound.qml.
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

class SoundPage : public Page {
public:
    Json d, apps, cards;
    SettingsRow *out_row = nullptr, *vol_row = nullptr, *mute_row = nullptr, *in_row = nullptr, *inv_row = nullptr;
    Dropdown *out_dd = nullptr, *in_dd = nullptr;
    Slider *vol = nullptr, *inv = nullptr;
    Label *vol_text = nullptr, *inv_text = nullptr, *none = nullptr;
    Toggle *mute = nullptr;
    Box *app_list = nullptr, *card_box = nullptr;
    SectionHeader *prof_head = nullptr;
    bool apps_read = false;
    long long app_touched = 0;   // last drag / click on an app row: the 3 s re-read waits, so a row is not rebuilt under the mouse
    int timer = -1;
    std::map<std::string, bool> vol_busy;
    std::map<std::string, std::pair<std::string, float>> vol_next;
    std::string sink_name, src_name;

    ~SoundPage() override { if (timer >= 0) Loop::get().cancel(timer); }

    void build(Box *b) override {
        b->add<SectionHeader>(tr("출력"));
        out_dd = dropdown_row(b, tr("소리를 재생할 장치 선택"), "", "g:speaker", {""}, 0, [this](int i) { pick("sink", d["sinks"][size_t(i)]["name"].str()); }, 240, &out_row);
        key(out_row, "s-out");
        vol_row = row(b, tr("볼륨"), "", "audio-volume-high");
        auto *vb = new Box(Box::Row, 14);
        vol_text = vb->add<Label>("", 13);
        vol_text->fixed_w = 26; vol_text->text_align = Align::End; vol_text->valign = Align::Center;
        vol = vb->add<Slider>(0, 1, 0);
        vol->valign = Align::Center;
        vol->changed = [this](float v) { vol_text->set_text(std::to_string(int(std::lround(v * 100)))); set_vol("sink", sink_name, v); };
        vol->released = [this](float v) { set_vol("sink", sink_name, v); };
        vol_row->set_control(vb);
        mute = toggle_row(b, tr("음소거"), "", "audio-volume-muted", [this](Toggle *, bool on) {
            ctx->call("sound.set_mute", Json::arr({"sink", sink_name, on}), guard([this](const Json &) { load(); }));
        }, &mute_row);

        b->add<SectionHeader>(tr("입력"));
        in_dd = dropdown_row(b, tr("말하거나 녹음할 장치 선택"), "", "audio-input-microphone", {""}, 0, [this](int i) { pick("source", d["sources"][size_t(i)]["name"].str()); }, 240, &in_row);
        key(in_row, "s-in");
        inv_row = row(b, tr("입력 볼륨"), "", "audio-input-microphone");
        auto *ib = new Box(Box::Row, 14);
        inv_text = ib->add<Label>("", 13);
        inv_text->fixed_w = 26; inv_text->text_align = Align::End; inv_text->valign = Align::Center;
        inv = ib->add<Slider>(0, 1, 0);
        inv->valign = Align::Center;
        inv->changed = [this](float v) { inv_text->set_text(std::to_string(int(std::lround(v * 100)))); set_vol("source", src_name, v); };
        inv->released = [this](float v) { set_vol("source", src_name, v); };
        inv_row->set_control(ib);

        // 앱 볼륨 (pactl sink-inputs): every app that plays now, its own volume and mute
        key(b->add<SectionHeader>(tr("앱 볼륨")), "s-apps");
        none = sub_text(b, tr("지금 소리를 내는 앱이 없습니다."));
        none->set_visible(false);
        app_list = b->add<Box>(Box::Column, 4);

        // 장치 프로필 (pactl cards): stereo / surround / HDMI / headset, or the card off
        prof_head = b->add<SectionHeader>(tr("장치 프로필"));
        key(prof_head, "s-profile");
        prof_head->set_visible(false);
        card_box = b->add<Box>(Box::Column, 4);

        b->add<SectionHeader>(tr("고급"));
        auto *adv = row(b, tr("고급 소리 설정"), tr("시스템 소리 볼륨, 장치 포트, 100% 넘는 볼륨"), "g:speaker");
        adv->chevron = true;
        adv->clicked = [this] { ctx->navigate("soundadv"); };
    }

    void shown() override {
        load(); load_apps(true); load_cards();
        arm();
    }
    void hidden() override { if (timer >= 0) { Loop::get().cancel(timer); timer = -1; } }
    // the app list is read again every 3 s while the page is on screen (an app that starts playing appears)
    void arm() {
        if (timer >= 0) Loop::get().cancel(timer);
        timer = Loop::get().after(3000, guard([this] { timer = -1; load_apps(false); arm(); }));
    }

    static int idx(const Json &l) {
        for (size_t i = 0; i < l.size(); i++) if (l[i]["default"].truthy()) return int(i);
        return 0;
    }

    void pick(const char *kind, const std::string &name) {
        ctx->call("sound.set_default", Json::arr({kind, name}), guard([this](const Json &) { load(); }));
    }

    void load() {
        ctx->call("sound.devices", Json::arr(), guard([this](const Json &r) {
            if (!r.has("sinks")) return;
            d = r;
            fill();
        }));
    }
    void fill() {
        const Json &sinks = d["sinks"], &srcs = d["sources"];
        auto names = [](const Json &l) { std::vector<std::string> o; for (size_t i = 0; i < l.size(); i++) o.push_back(l[i]["desc"].str()); if (o.empty()) o.push_back(""); return o; };
        out_dd->set_items(names(sinks));
        out_dd->set_current(idx(sinks));
        out_row->set_subtitle(sinks.size() ? "" : tr("출력 장치를 찾지 못했습니다"));
        in_dd->set_items(names(srcs));
        in_dd->set_current(idx(srcs));
        in_row->set_subtitle(srcs.size() ? "" : tr("마이크를 찾지 못했습니다"));
        const Json &sink = sinks.size() ? sinks[size_t(idx(sinks))] : Json::none();
        const Json &src = srcs.size() ? srcs[size_t(idx(srcs))] : Json::none();
        sink_name = sink["name"].str();
        src_name = src["name"].str();
        vol_row->set_enabled(sinks.size() > 0);
        mute_row->set_enabled(sinks.size() > 0);
        inv_row->set_enabled(srcs.size() > 0);
        vol->set_value(float(sink["volume"].d()));
        vol_text->set_text(sinks.size() ? std::to_string(int(std::lround(sink["volume"].d() * 100))) : "");
        mute->set_checked(sink["mute"].b(), false);
        inv->set_value(float(src["volume"].d()));
        inv_text->set_text(srcs.size() ? std::to_string(int(std::lround(src["volume"].d() * 100))) : "");
    }

    // volume while dragging: one pactl call at a time, the newest value next (calls in parallel could finish
    // out of order and leave an older volume set)
    void set_vol(const std::string &kind, const std::string &name, float v) {
        if (vol_busy[kind]) { vol_next[kind] = {name, v}; return; }
        vol_busy[kind] = true;
        bool app = sk::starts(kind, "app");           // "app<id>": the volume of one app's stream
        if (app) app_touched = now_ms();
        Json args = app ? Json::arr({name, v}) : Json::arr({kind, name, v});
        ctx->call(app ? "sound.set_app_volume" : "sound.set_volume", std::move(args), guard([this, kind](const Json &) {
            vol_busy[kind] = false;
            auto it = vol_next.find(kind);
            if (it != vol_next.end()) { auto n = it->second; vol_next.erase(it); set_vol(kind, n.first, n.second); }
        }));
    }

    void load_apps(bool force) {
        if (!force && now_ms() - app_touched < 4000) return;
        ctx->call("sound.apps", Json::arr(), guard([this](const Json &r) {
            if (!r.is_arr()) return;
            apps_read = true;
            if (r.dump() == apps.dump() && apps.is_arr()) return;   // same list: the rows stay as they are
            apps = r;
            fill_apps();
        }));
    }
    void fill_apps() {
        none->set_visible(apps_read && apps.size() == 0);
        app_list->clear();
        for (size_t k = 0; k < apps.size(); k++) {
            const Json &a = apps[k];
            std::string icon = a["icon"].str(), media = a["media"].str(), name = a["name"].str();
            auto *r = row(app_list, name, media != name ? media : "", icon.empty() ? "g:speaker" : icon);
            auto *ctl = new Box(Box::Row, 10);
            std::string id = a["id"].str();
            bool muted = a["mute"].b();
            auto *bt = ctl->add<Button>(muted ? tr("음소거 해제") : tr("음소거"));
            bt->glyph = muted ? "volume-x" : "volume-2";
            bt->valign = Align::Center;
            bt->clicked = [this, id, muted] {
                app_touched = 0;
                ctx->call("sound.set_app_mute", Json::arr({id, !muted}), guard([this](const Json &) { load_apps(true); }));
            };
            auto *sl = ctl->add<Slider>(0, 1, float(a["volume"].d()));
            sl->valign = Align::Center;
            sl->changed = [this, id](float v) { set_vol("app" + id, id, v); };
            sl->released = [this, id](float v) { set_vol("app" + id, id, v); };
            r->set_control(ctl);
        }
        ctx->window()->request_layout();
    }

    void load_cards() {
        ctx->call("sound.cards", Json::arr(), guard([this](const Json &r) {
            if (!r.is_arr()) return;
            cards = r;
            prof_head->set_visible(cards.size() > 0);
            card_box->clear();
            for (size_t k = 0; k < cards.size(); k++) {
                const Json &c = cards[k];
                std::vector<std::string> items;
                int cur = 0;
                for (size_t i = 0; i < c["profiles"].size(); i++) {
                    items.push_back(c["profiles"][i]["desc"].str());
                    if (c["profiles"][i]["name"].str() == c["active"].str()) cur = int(i);
                }
                std::string card = c["name"].str();
                std::vector<std::string> pnames;
                for (size_t i = 0; i < c["profiles"].size(); i++) pnames.push_back(c["profiles"][i]["name"].str());
                dropdown_row(card_box, c["desc"].str(), "", "g:speaker", items, cur, [this, card, pnames](int i) {
                    ctx->call("sound.set_profile", Json::arr({card, pnames[size_t(i)]}), guard([this](const Json &rr) {
                        if (!ok(rr)) ctx->toast(tr("프로필을 바꾸지 못했습니다"), "g:cross");
                        load(); load_cards();
                    }));
                }, 260);
            }
            ctx->window()->request_layout();
        }));
    }
};
} // namespace
DS_SETTINGS_PAGE("sound", SoundPage);
} // namespace ds::settings
