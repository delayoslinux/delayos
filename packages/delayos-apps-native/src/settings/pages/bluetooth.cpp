// 하는 일: Bluetooth 페이지예요. 켜고 끄기, 주변 장치 찾기, 연결·연결 끊기·제거를 하고 다른 장치 페이지로 가는 줄을 보여요.
// 부르는 곳: app.cpp 가 registry id "bluetooth" 로 만들어요. 뒷단: sb/bt.cpp (bt.state/power/scan/connect/disconnect/remove).
// Port of qml/pages/Bluetooth.qml.
#include "../s5util.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace s5;

class BluetoothPage : public Page {
public:
    SettingsRow *power_row = nullptr;
    Toggle *power = nullptr;
    Button *add_btn = nullptr;
    Label *none = nullptr;
    Box *list = nullptr;
    Json st;
    bool scanning = false;
    std::string busy_mac;

    void build(Box *b) override {
        power = toggle_row(b, "Bluetooth", "", "network-bluetooth", [this](Toggle *, bool on) {
            ctx->call("bt.power", Json::arr({on}), guard([this](const Json &r) {
                if (!r.has("error")) apply(r); else load();
            }));
        }, &power_row);
        key(power_row, "bt-power");

        auto *hd = b->add<Box>(Box::Row, 8);
        hd->pad[0] = 28; hd->pad[2] = 8;
        auto *h = hd->add<SectionHeader>(tr("장치"));
        h->stretch = 1;
        add_btn = hd->add<Button>(tr("장치 추가"), [this] { scan(); });
        add_btn->variant = Button::Subtle;
        add_btn->glyph = "plus";

        none = sub_text(b, tr("Bluetooth를 켜면 장치가 표시됩니다."));
        list = b->add<Box>(Box::Column, 4);

        b->add<SectionHeader>(tr("기타 장치"));
        link(b, "input-mouse", tr("마우스 및 터치패드"), tr("버튼, 포인터 속도, 스크롤"), "mouse");
        link(b, "input-keyboard", tr("키보드"), tr("입력 언어 및 자판 배열"), "time#kbd");
        link(b, "g:gamepad", tr("게임 컨트롤러"), tr("게임패드 및 조이스틱"), "gamepads");
        link(b, "printer", tr("프린터 및 스캐너"), "", "printers");
        apply(Json());
    }

    void link(Box *b, const std::string &icon, const std::string &t, const std::string &s, const std::string &page) {
        auto *r = row(b, t, s, icon);
        r->chevron = true;
        r->clicked = [this, page] { ctx->navigate(page); };
    }

    void shown() override { load(); }

    void load() {
        ctx->call("bt.state", Json::arr(), guard([this](const Json &r) { if (!r.has("error")) apply(r); }));
    }

    // 8 s of looking around; the answer comes when it is over, and the button says so meanwhile
    void scan() {
        if (scanning) return;
        scanning = true;
        add_btn->set_text(tr("찾는 중…"));
        add_btn->set_enabled(false);
        ctx->call("bt.scan", Json::arr({8}), guard([this](const Json &r) {
            scanning = false;
            add_btn->set_text(tr("장치 추가"));
            if (!r.has("error")) st = r;
            apply(st);
        }));
    }

    void apply(const Json &r) {
        if (r.is_obj()) st = r;
        bool avail = !st.is_obj() || !st.has("available") || st["available"].b();
        bool on = st.is_obj() && st["powered"].b();
        power->set_checked(on, false);
        power_row->set_subtitle(!avail ? tr("Bluetooth 어댑터를 찾지 못했습니다")
                                       : on ? tr("켜짐 · 다른 장치에서 이 PC를 찾을 수 있습니다") : tr("꺼짐"));
        power_row->set_enabled(avail);
        add_btn->set_enabled(on && !scanning);
        Json devs = st.is_obj() ? st["devices"] : Json();
        size_t n = devs.is_arr() ? devs.size() : 0;
        none->set_text(on ? tr("장치가 없습니다. 장치를 페어링 모드로 두고 '장치 추가'를 누르세요.") : tr("Bluetooth를 켜면 장치가 표시됩니다."));
        none->set_visible(n == 0);
        list->clear();
        for (size_t k = 0; k < n; k++) device(devs[k]);
        ctx->window()->request_layout();
    }

    void device(const Json &d) {
        std::string mac = d["mac"].str(), name = d["name"].str();
        bool conn = d["connected"].b(), paired = d["paired"].b();
        std::string sub = conn ? tr("연결됨") : paired ? tr("페어링됨") : tr("사용 가능");
        if (d["battery"].truthy()) sub += tr(" · 배터리 ") + std::to_string(d["battery"].i()) + "%";
        auto *r = row(list, name, sub, d["icon"].str());
        auto *c = new Box(Box::Row, 8);
        auto *bt = c->add<Button>(conn ? tr("연결 끊기") : tr("연결"));
        bt->variant = conn ? Button::Ghost : Button::Accent;
        bt->set_enabled(busy_mac != mac);
        bt->clicked = [this, mac, name, conn] {
            busy_mac = mac;
            ctx->call(conn ? "bt.disconnect" : "bt.connect", Json::arr({mac}), guard([this, name, conn](const Json &res) {
                busy_mac.clear();
                // a device that wants a PIN typed or confirmed: this pairing only does "Just Works", so say so
                if (res["pin"].truthy()) pin_dialog(name);
                else if (res.has("ok") && !res["ok"].truthy())
                    ctx->toast(conn ? tr("연결을 끊지 못했습니다") : tr("연결하지 못했습니다"), "g:cross");
                load();
            }));
            load_busy();
        };
        if (paired) {
            auto *rm = c->add<Button>(tr("제거"));
            rm->clicked = [this, mac] {
                ctx->call("bt.remove", Json::arr({mac}), guard([this](const Json &res) {
                    if (res.has("error") || (res.has("ok") && !res["ok"].truthy())) ctx->toast(tr("항목을 제거하지 못했습니다"), "g:cross");
                    load();
                }));
            };
        }
        r->set_control(c);
    }
    void load_busy() { apply(st); }

    void pin_dialog(const std::string &name) {
        Dialog::open(ctx->window(), tr("PIN이 필요한 장치입니다"),
                     arg(tr("%1 장치는 페어링할 때 PIN이나 암호 키를 입력하거나 확인해야 합니다. Bluetooth 고급 설정의 '장치 추가'에서 연결하세요."), name),
                     {tr("고급 설정 열기"), tr("닫기")}, guard([](int i) {
                         if (i == 0) sk::detach({"kcmshell6", "kcm_bluetooth"});
                     }), 0, 1);
    }
};
} // namespace
DS_SETTINGS_PAGE("bluetooth", BluetoothPage);
} // namespace ds::settings
