// 하는 일: 네트워크 및 인터넷 페이지예요. 연결 상태 카드, Wi-Fi 켜기와 주변 네트워크 연결(암호 입력), 이더넷, 비행기 모드, VPN 요약, 방화벽을 다뤄요.
// 부르는 곳: app.cpp 가 registry id "network" 로 만들어요. 뒷단: sb/net.cpp (net.state/wifi_list/connect/…), delay-sys-helper tools-service.
// Port of qml/pages/Network.qml.
#include "../s5util.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace s5;

class NetworkPage : public Page {
public:
    Json st, nets;
    bool scanning = false, fw_busy = false, fw_want = false;
    std::string busy_ssid;
    Box *root = nullptr;
    int wifi_ver = 0;

    void build(Box *b) override { root = b; render(); }
    void shown() override { load(); }

    // state first, then the nearby networks when Wi-Fi is on (the order matters)
    void load() {
        ctx->call("net.state", Json::arr(), guard([this](const Json &r) {
            if (r.has("error")) return;
            st = r;
            render();
            if (r["hasWifi"].b() && r["wifiOn"].b()) scan(false);
        }));
    }
    void scan(bool re) {
        scanning = true;
        render();
        ctx->call("net.wifi_list", Json::arr({re}), guard([this](const Json &r) {
            scanning = false;
            if (r.is_arr()) nets = r;
            render();
        }));
    }

    // without a password first; when that fails on a secure network, then the password window
    void connect(const Json &n, const std::string &pw) {
        std::string ssid = n["ssid"].str();
        bool secure = n["secure"].b();
        busy_ssid = ssid;
        render();
        ctx->call("net.connect", Json::arr({ssid, pw}), guard([this, ssid, secure, pw](const Json &r) {
            busy_ssid.clear();
            if (r["ok"].truthy()) ctx->toast(arg(tr("%1에 연결했습니다"), ssid));
            else if (secure && pw.empty()) { password_dialog(ssid, secure); return; }
            else ctx->toast(tr("연결하지 못했습니다"), "g:cross");
            load();
        }));
        (void)n;
    }

    void password_dialog(const std::string &ssid, bool secure) {
        form_dialog(ctx->window(), ssid, tr("네트워크 보안 키를 입력하세요"), tr("연결"), {{tr("암호"), true, ""}},
                    bguard(this, [this, ssid, secure](const std::vector<std::string> &v) {
                        // (WPA keys are 8 characters or more, WEP keys 5 or 13: fewer than 5 cannot be right)
                        if (v[0].size() < 5 && !v[0].empty()) { ctx->toast(tr("보안 키가 너무 짧습니다"), "g:cross"); return false; }
                        Json n; n.set("ssid", ssid); n.set("secure", secure);
                        connect(n, v[0]);
                        return true;
                    }));
    }

    void set_firewall(bool on) {
        if (fw_busy) return;
        fw_busy = true; fw_want = on;
        render();
        ctx->spawn("net-firewall", {"pkexec", "/usr/lib/delayos/delay-sys-helper", "tools-service", "delay-firewall", on ? "on" : "off"}, {},
                   guard([this](int rc) {
                       fw_busy = false;
                       if (rc == 0) ctx->toast(fw_want ? tr("방화벽을 켰습니다") : tr("방화벽을 껐습니다"));
                       else if (!Ctx::cancelled(rc)) ctx->toast(tr("방화벽 설정을 바꾸지 못했습니다"), "g:cross");
                       load();
                   }));
    }

    std::string conn_text() const {
        const Json &a = st["active"];
        if (!a.is_obj()) return tr("연결되지 않음");
        return (a["type"].str() == "wifi" ? std::string("Wi-Fi") : tr("이더넷")) + " · " + a["conn"].str()
               + (st["connectivity"].str() == "full" ? tr(" · 인터넷에 연결됨") : tr(" · 인터넷 없음"));
    }

    void render() {
        root->clear();
        bool has_wifi = st["hasWifi"].b(), wifi_on = st["wifiOn"].b();
        const Json &act = st["active"];

        // status card
        auto *card = root->add<CardBox>(Box::Row, 16);
        card->padding(18);
        card->fixed_h = 92;
        bool wifi_link = act.is_obj() ? act["type"].str() == "wifi" : has_wifi;
        auto *ic = card->add<Icon>(wifi_link ? "network-wireless" : "network-wired", 40);
        ic->valign = Align::Center; ic->full_colour = true;
        auto *col = card->add<Box>(Box::Column, 2);
        col->stretch = 1; col->valign = Align::Center;
        col->add<Label>(act.is_obj() ? act["conn"].str() : tr("연결 안 됨"), 17, Weight::SemiBold);
        auto *ct = col->add<Label>(conn_text() + (st["ip"].str().empty() ? "" : "  ·  IP " + st["ip"].str()), 12);
        ct->tone = Tone::Secondary;
        if (act.is_obj()) {
            auto *pb = card->add<Button>(tr("속성"), [this] { ctx->navigate("netprops"); });
            pb->valign = Align::Center;
        }

        // Wi-Fi
        SettingsRow *wr = row(root, "Wi-Fi", !has_wifi ? tr("Wi-Fi 어댑터가 없습니다") : wifi_on ? tr("사용 가능한 네트워크 표시") : tr("꺼짐"), "network-wireless");
        key(wr, "wifi");
        wr->set_enabled(has_wifi);
        auto *wc = new Box(Box::Row, 10);
        if (has_wifi && wifi_on) {
            auto *rb = wc->add<Button>(scanning ? tr("새로 고치는 중…") : tr("새로 고침"), [this] { scan(true); });
            rb->glyph = "view-refresh";
            rb->set_enabled(!scanning);
        }
        auto *wt = wc->add<Toggle>(has_wifi && wifi_on, [this](bool on) {
            st.set("wifiOn", on);
            ctx->call("net.set_wifi", Json::arr({on}), guard([this](const Json &) { load(); }));
        });
        wt->valign = Align::Center;
        wr->set_control(wc);

        if (has_wifi && wifi_on && nets.is_arr()) {
            for (size_t k = 0; k < nets.size(); k++) wifi_net(nets[k]);
        }

        // Ethernet: one key a card, the first stays "ethernet", network#ethernet-<dev> reaches the others
        int ei = 0;
        for (size_t k = 0; st["devices"].is_arr() && k < st["devices"].size(); k++) {
            const Json &d = st["devices"][k];
            if (d["type"].str() != "ethernet") continue;
            std::string state = d["state"].str();
            std::string sub = sk::starts(state, "connected") ? tr("연결됨 · ") + d["conn"].str()
                            : state == "unavailable" ? tr("케이블이 연결되지 않음") : tr("연결 안 됨");
            auto *er = row(root, tr("이더넷 (") + d["dev"].str() + ")", sub, "network-wired");
            key(er, ei == 0 ? "ethernet" : "ethernet-" + d["dev"].str());
            ei++;
        }

        // airplane mode
        SettingsRow *ar = nullptr;
        auto *at = toggle_row(root, tr("비행기 모드"), tr("Wi-Fi, Bluetooth 등 모든 무선 통신을 끕니다"), "g:airplane", [this](Toggle *, bool on) {
            st.set("airplane", on);
            ctx->call("net.set_airplane", Json::arr({on}), guard([this](const Json &r) {
                if (!ok(r)) ctx->toast(tr("비행기 모드를 바꾸지 못했습니다"), "g:cross");
                load();
            }));
        }, &ar);
        at->set_checked(st["airplane"].b(), false);
        key(ar, "airplane");

        // VPN summary
        std::string vs;
        for (size_t k = 0; st["vpns"].is_arr() && k < st["vpns"].size(); k++)
            vs += (k ? ", " : "") + st["vpns"][k]["name"].str() + (st["vpns"][k]["active"].b() ? tr(" (연결됨)") : "");
        auto *vr = row(root, "VPN", vs.empty() ? tr("VPN 연결 추가, 연결 및 관리") : vs, "network-vpn");
        vr->chevron = true;
        vr->clicked = [this] { ctx->navigate("netadv"); };
        key(vr, "vpn");

        // firewall
        const Json &fw = st["firewall"];
        if (fw.is_obj() && fw["installed"].b()) {
            root->add<SectionHeader>(tr("보안"));
            std::string other = fw["other"].str();
            bool boot_off = fw["bootOff"].b(), on = fw["on"].b();
            std::string sub = fw_busy ? tr("바꾸는 중…")
                : !other.empty() ? tr("다른 방화벽(") + other + tr(")을 쓰고 있어서 DelayOS 방화벽은 꺼져 있습니다")
                : boot_off ? tr("부팅 옵션(delay.firewall=off)으로 꺼져 있습니다")
                : on ? tr("밖에서 이 PC로 먼저 걸어오는 연결을 막습니다. 내가 시작한 연결과 집 안 네트워크의 게임, 스트리밍, 기기 연결은 그대로 됩니다.")
                       + (fw["rules"].i() > 0 ? tr(" 직접 연 포트 규칙 ") + std::to_string(fw["rules"].i()) + tr("개.") : std::string())
                : tr("꺼져 있습니다. 이 PC의 열린 포트에 다른 기기가 접속할 수 있습니다. 공용 Wi-Fi에서는 켜 두세요.");
            SettingsRow *fr = nullptr;
            auto *ft = toggle_row(root, tr("방화벽"), sub, "g:shield", [this](Toggle *t, bool want) {
                if (want) { set_firewall(true); return; }
                t->set_checked(true, false);
                Dialog::open(ctx->window(), tr("방화벽을 끌까요?"),
                             tr("끄면 이 PC에서 열려 있는 모든 포트(원격 접속, 파일 공유 등)에 같은 네트워크의 다른 기기가 접속할 수 있습니다. 공용 Wi‑Fi에서는 끄지 마세요. 언제든 여기서 다시 켤 수 있습니다."),
                             {tr("끄기"), tr("취소")}, guard([this](int i) { if (i == 0) set_firewall(false); }), 0, 1);
            }, &fr);
            ft->set_checked(on, false);
            ft->set_enabled(!fw_busy && other.empty() && !boot_off);
            key(fr, "firewall");
        }

        root->add<SectionHeader>(tr("관련 설정"));
        auto *r1 = row(root, tr("네트워크 속성"), tr("IP, DNS, 데이터 통신 연결, 프록시, 모바일 핫스팟"), "g:web");
        r1->chevron = true; r1->clicked = [this] { ctx->navigate("netprops"); };
        key(r1, "netprops");
        auto *r2 = row(root, tr("고급 네트워크 설정"), tr("VPN, IPv6, 회사 Wi-Fi(802.1X) 및 기타 옵션"), "configure");
        r2->chevron = true; r2->clicked = [this] { ctx->navigate("netadv"); };
        ctx->window()->request_layout();
    }

    void wifi_net(const Json &n) {
        std::string ssid = n["ssid"].str();
        int sig = (int)n["signal"].i();
        bool in_use = n["inUse"].b(), known = n["known"].b(), secure = n["secure"].b();
        std::string sub = in_use ? tr("연결됨") : known ? tr("저장됨") : "";
        sub += (in_use || known ? " · " : "") + (secure ? tr("보안") : tr("개방형"));
        auto *wrap = root->add<Box>(Box::Column, 0);
        wrap->pad[3] = 24;
        auto *r = row(wrap, ssid, sub, sig > 66 ? "network-wireless-signal-excellent" : sig > 33 ? "network-wireless-signal-good" : "network-wireless-signal-weak");
        auto *c = new Box(Box::Row, 8);
        auto *cb = c->add<Button>(busy_ssid == ssid ? "…" : in_use ? tr("연결 끊기") : tr("연결"), [this, n, ssid, in_use, secure, known] {
            if (in_use) {
                std::string dev;
                for (size_t k = 0; st["devices"].is_arr() && k < st["devices"].size(); k++)
                    if (st["devices"][k]["type"].str() == "wifi") { dev = st["devices"][k]["dev"].str(); break; }
                ctx->call("net.disconnect", Json::arr({dev}), guard([this](const Json &) { load(); }));
            } else if (secure && !known) password_dialog(ssid, secure);
            else connect(n, "");
        });
        cb->variant = in_use ? Button::Ghost : Button::Accent;
        cb->set_enabled(busy_ssid.empty());
        if (known) c->add<Button>(tr("삭제"), [this, ssid] {
            ctx->call("net.forget", Json::arr({ssid}), guard([this](const Json &r2) {
                if (!r2["ok"].truthy()) ctx->toast(tr("연결을 삭제하지 못했습니다"), "g:cross");
                load();
            }));
        });
        r->set_control(c);
    }
};
} // namespace
DS_SETTINGS_PAGE("network", NetworkPage);
} // namespace ds::settings
