// 하는 일: 고급 네트워크 설정 페이지예요. VPN 가져오기·연결·이름 바꾸기·삭제, 연결별 IPv6, 회사 Wi-Fi(802.1X), 저장된 모든 연결을 다뤄요.
// 부르는 곳: app.cpp 가 registry id "netadv" 로 만들어요. 뒷단: sb/netadv.cpp (netadv.state/up/delete/rename/vpn_import/set_ipv6/enterprise).
// Port of qml/pages/NetworkAdvanced.qml.
#include "../s5util.h"
#include "ui/portal.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace s5;

class NetAdvPage : public Page {
public:
    Json st;
    std::string busy;               // uuid of the profile being changed ("8021x" for the Wi-Fi form, "import")
    Box *vpn_box = nullptr, *v6_box = nullptr, *ent_box = nullptr, *all_box = nullptr;
    SectionHeader *v6_head = nullptr, *ent_head = nullptr, *all_head = nullptr;
    SettingsRow *import_row = nullptr, *ent_row = nullptr;
    Button *import_btn = nullptr, *ent_btn = nullptr;

    bool has_ovpn() const {
        const Json &p = st["plugins"];
        for (size_t k = 0; p.is_arr() && k < p.size(); k++) if (p[k].str() == "openvpn") return true;
        return false;
    }

    void build(Box *b) override {
        b->add<SectionHeader>("VPN");
        import_row = row(b, tr("VPN 추가: 파일 가져오기"), "", "list-add");
        key(import_row, "na-vpnadd");
        import_btn = new Button(tr("파일 찾아보기"), [this] { pick_file(); });
        import_row->set_control(import_btn);
        vpn_box = b->add<Box>(Box::Column, 4);

        v6_head = b->add<SectionHeader>("IPv6");
        key(v6_head, "na-ipv6");
        v6_box = b->add<Box>(Box::Column, 4);

        ent_head = b->add<SectionHeader>(tr("회사 또는 학교 Wi-Fi (802.1X)"));
        ent_box = b->add<Box>(Box::Column, 4);
        ent_row = row(ent_box, tr("회사 Wi-Fi에 연결"), tr("WPA2/WPA3-Enterprise · PEAP 또는 TTLS, 사용자 이름과 암호"), "network-wireless");
        key(ent_row, "na-8021x");
        ent_btn = new Button(tr("설정"), [this] { enterprise_dialog({}); });
        ent_btn->variant = Button::Accent;
        ent_row->set_control(ent_btn);

        all_head = b->add<SectionHeader>(tr("저장된 모든 연결"));
        key(all_head, "na-all");
        all_box = b->add<Box>(Box::Column, 4);
        render();
    }

    void shown() override { load(); }
    void load() { ctx->call("netadv.state", Json::arr(), guard([this](const Json &r) { if (!r.has("error")) { st = r; render(); } })); }

    static std::string type_label(const std::string &t) {
        if (t == "802-11-wireless") return "Wi-Fi";
        if (t == "802-3-ethernet") return tr("이더넷");
        if (t == "vpn") return "VPN";
        if (t == "wireguard") return "WireGuard";
        if (t == "bridge") return tr("브리지");
        if (t == "bond") return tr("본딩");
        if (t == "vlan") return "VLAN";
        if (t == "gsm" || t == "cdma") return tr("모바일 데이터");
        if (t == "bluetooth") return "Bluetooth";
        if (t == "tun") return tr("터널");
        if (t == "wifi-p2p") return "Wi-Fi Direct";
        return t;
    }
    static std::string kind_label(const std::string &k) {
        return k == "wireguard" ? "WireGuard" : k == "openvpn" ? "OpenVPN" : k == "vpnc" ? "Cisco VPN" : k == "openconnect" ? "OpenConnect" : k;
    }

    // one answer for every action: toast, then the lists again
    void act(const std::string &fn, Json args, const std::string &uuid, const std::string &ok_t, const std::string &fail_t) {
        if (!busy.empty()) return;
        busy = uuid;
        render();
        ctx->call(fn, std::move(args), guard([this, ok_t, fail_t](const Json &r) {
            busy.clear();
            if (!r.has("error") && r["ok"].is_str() == false && r["ok"].truthy()) { if (!ok_t.empty()) ctx->toast(ok_t); }
            else ctx->toast(fail_t, "g:cross");
            load();
        }));
    }

    void import_file(const std::string &path) {
        if (!busy.empty()) return;
        busy = "import";
        render();
        ctx->call("netadv.vpn_import", Json::arr({path}), guard([this](const Json &r) {
            busy.clear();
            std::string m = r["msg"].str();
            if (!r.has("error") && r["ok"].truthy()) ctx->toast(tr("VPN을 추가했습니다"));
            else if (m == "type") ctx->toast(has_ovpn() ? tr(".conf(WireGuard) 또는 .ovpn(OpenVPN) 파일만 가져올 수 있습니다") : tr(".conf(WireGuard) 파일만 가져올 수 있습니다"), "g:cross");
            else if (m == "plugin") ctx->toast(tr("OpenVPN 지원(networkmanager-openvpn)이 설치되어 있지 않습니다"), "g:cross");
            else ctx->toast(tr("VPN 파일을 가져오지 못했습니다"), "g:cross");
            load();
        }));
    }

    void pick_file() {
        if (!busy.empty()) return;
        portal::ChooserOptions o;
        o.title = tr("VPN 설정 파일 선택");
        o.filters = has_ovpn() ? std::vector<portal::Filter>{{tr("VPN 설정 파일 (*.conf *.ovpn)"), {"*.conf", "*.ovpn"}}}
                               : std::vector<portal::Filter>{{tr("WireGuard 설정 파일 (*.conf)"), {"*.conf"}}};
        o.current_folder = sk::home() + "/Downloads";
        portal::choose_file(o, guard([this](std::vector<std::string> uris) {
            if (uris.empty()) return;
            std::string p = portal::uri_to_path(uris[0]);
            if (!p.empty()) import_file(p);
        }));
    }

    void render() {
        bool idle = busy.empty();
        const Json &plugins = st["plugins"];
        (void)plugins;
        import_row->set_subtitle(has_ovpn() ? tr("WireGuard 설정 파일(.conf) 또는 OpenVPN 파일(.ovpn)") : tr("WireGuard 설정 파일(.conf)"));
        import_btn->set_text(busy == "import" ? tr("가져오는 중…") : tr("파일 찾아보기"));
        import_btn->set_enabled(idle);

        vpn_box->clear();
        Json vpns = st["vpns"].is_arr() ? st["vpns"] : Json::arr();
        for (size_t k = 0; k < vpns.size(); k++) {
            Json v = vpns[k];
            std::string uuid = v["uuid"].str(), name = v["name"].str();
            bool active = v["active"].b();
            auto *r = row(vpn_box, name, kind_label(v["kind"].str()) + (active ? tr(" · 연결됨") : ""), "network-vpn");
            auto *c = new Box(Box::Row, 8);
            auto *cb = c->add<Button>(busy == uuid ? "…" : active ? tr("연결 끊기") : tr("연결"), [this, uuid, name, active] {
                act("netadv.up", Json::arr({uuid, !active}), uuid,
                    active ? tr("VPN 연결을 끊었습니다") : arg(tr("%1에 연결했습니다"), name),
                    active ? tr("연결을 끊지 못했습니다") : tr("VPN에 연결하지 못했습니다"));
            });
            cb->variant = active ? Button::Ghost : Button::Accent;
            cb->set_enabled(idle);
            c->add<Button>(tr("이름 바꾸기"), [this, uuid, name] { rename_dialog(uuid, name); })->set_enabled(idle);
            c->add<Button>(tr("삭제"), [this, uuid, name] { delete_dialog(uuid, name); })->set_enabled(idle);
            r->set_control(c);
        }
        if (vpns.size() == 0) row(vpn_box, tr("VPN 연결이 없습니다"), tr("VPN 제공자에게 받은 설정 파일을 가져오세요"), "network-vpn");

        v6_box->clear();
        Json v6 = st["ipv6"].is_arr() ? st["ipv6"] : Json::arr();
        for (size_t k = 0; k < v6.size(); k++) {
            Json c = v6[k];
            std::string uuid = c["uuid"].str(), type = c["type"].str();
            bool on = c["on"].b();
            auto *r = row(v6_box, c["name"].str(), arg(tr("IPv6 사용 · %1 (%2)"), type_label(type), c["dev"].str()),
                          type == "802-11-wireless" ? "network-wireless" : "network-wired");
            auto *t = new Toggle(on);
            t->set_enabled(idle);
            t->changed = [this, t, uuid](bool v) {
                busy = uuid;
                ctx->call("netadv.set_ipv6", Json::arr({uuid, v}), guard([this, t, v](const Json &res) {
                    busy.clear();
                    if (res.has("error") || !res["ok"].truthy()) { t->set_checked(!v, false); ctx->toast(tr("IPv6 설정을 바꾸지 못했습니다"), "g:cross"); }
                    load();
                }));
            };
            r->set_control(t);
        }
        if (v6.size() == 0) row(v6_box, tr("사용 중인 연결이 없습니다"), "", "network-disconnect");

        bool wifi = st["hasWifi"].b();
        ent_head->set_visible(wifi);
        ent_box->set_visible(wifi);
        ent_btn->set_text(busy == "8021x" ? tr("연결 중…") : tr("설정"));
        ent_btn->set_enabled(idle);

        all_box->clear();
        Json all = st["all"].is_arr() ? st["all"] : Json::arr();
        for (size_t k = 0; k < all.size(); k++) {
            Json c = all[k];
            std::string uuid = c["uuid"].str(), name = c["name"].str(), type = c["type"].str();
            bool vpn = type == "vpn" || type == "wireguard";
            std::string sub = type_label(type);
            if (c["active"].b()) sub += tr(" · 연결됨") + (c["dev"].str().empty() ? "" : " (" + c["dev"].str() + ")");
            auto *r = row(all_box, name, sub, type == "802-11-wireless" ? "network-wireless" : vpn ? "network-vpn" : "network-wired");
            auto *d = new Button(tr("삭제"), [this, uuid, name] { delete_dialog(uuid, name); });
            d->set_enabled(idle);
            r->set_control(d);
        }
        ctx->window()->request_layout();
    }

    void delete_dialog(const std::string &uuid, const std::string &name) {
        Dialog::open(ctx->window(), tr("이 연결을 삭제할까요?"),
                     arg(tr("'%1' 연결과 저장된 암호가 삭제됩니다. 다시 쓰려면 처음부터 다시 설정해야 합니다."), name),
                     {tr("삭제"), tr("취소")}, guard([this, uuid](int i) {
                         if (i == 0) act("netadv.delete", Json::arr({uuid}), uuid, tr("연결을 삭제했습니다"), tr("연결을 삭제하지 못했습니다"));
                     }), 0, 1);
    }

    void rename_dialog(const std::string &uuid, const std::string &name) {
        form_dialog(ctx->window(), tr("VPN 이름 바꾸기"), "", tr("바꾸기"), {{tr("이름"), false, name}},
                    bguard(this, [this, uuid, name](const std::vector<std::string> &v) {
                        std::string n = sk::strip(v[0]);
                        if (n.empty()) { ctx->toast(tr("이름을 입력하세요"), "g:cross"); return false; }
                        if (n != name) act("netadv.rename", Json::arr({uuid, n}), uuid, "", tr("이름을 바꾸지 못했습니다"));
                        return true;
                    }));
    }

    // fields: ssid, method (0 PEAP / 1 TTLS), id, password, anonymous id, CA (0 none / 1 system)
    void enterprise_dialog(std::vector<std::string> keep) {
        if (keep.size() < 6) keep = {"", "0", "", "", "", "1"};
        std::vector<FormField> f = {
            {tr("네트워크 이름 (SSID)"), false, keep[0]},
            {"", false, keep[1], tr("인증 방법"), {"PEAP (MSCHAPv2)", "TTLS (MSCHAPv2)"}},
            {tr("사용자 이름 (ID)"), false, keep[2]},
            {tr("암호"), true, keep[3]},
            {tr("익명 ID (선택)"), false, keep[4]},
            {"", false, keep[5], tr("CA 인증서"), {tr("확인 안 함"), tr("시스템 인증서 사용")}},
        };
        form_dialog(ctx->window(), tr("회사 Wi-Fi에 연결"), tr("네트워크 관리자에게 받은 정보를 입력하세요"), tr("연결"), f,
                    bguard(this, [this](const std::vector<std::string> &v) {
                        if (!busy.empty()) return true;
                        std::string ssid = sk::strip(v[0]);
                        if (ssid.empty() || sk::strip(v[2]).empty() || v[3].empty()) {
                            ctx->toast(tr("네트워크 이름, 사용자 이름, 암호를 입력하세요"), "g:cross");
                            return false;
                        }
                        busy = "8021x";
                        render();
                        ctx->call("netadv.enterprise", Json::arr({ssid, v[1] == "1" ? "ttls" : "peap", v[2], v[3], v[4], v[5] == "0" ? "none" : "system"}),
                                  guard([this, ssid, v](const Json &r) {
                                      busy.clear();
                                      if (!r.has("error") && r["ok"].truthy()) ctx->toast(arg(tr("%1에 연결했습니다"), ssid));
                                      else if (r["msg"].str() == "format") ctx->toast(tr("입력한 값의 형식이 맞지 않습니다"), "g:cross");
                                      else ctx->toast(tr("연결하지 못했습니다. 사용자 이름, 암호, 인증 방법을 확인하세요"), "g:cross");
                                      load();
                                  }));
                        return true;
                    }), 440);
    }
};
} // namespace
DS_SETTINGS_PAGE("netadv", NetAdvPage);
} // namespace ds::settings
