// 하는 일: 네트워크 속성 페이지예요. 쓰는 연결의 IP·DNS·데이터 통신 연결, 프록시, 모바일 핫스팟을 보여 주고 바꿔요.
// 부르는 곳: app.cpp 가 registry id "netprops" 로 만들어요. 뒷단: sb/net.cpp (net.props/set_ipv4/set_dns/set_metered/proxy/set_proxy/hotspot/set_hotspot).
// Port of qml/pages/NetworkProps.qml.
#include "../s5util.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace s5;

class NetPropsPage : public Page {
public:
    Json pr, px, hs;
    bool read = false, busy = false;
    int ip_pick = -1, dns_pick = -1;          // the choice in the lists before it is saved
    std::string proxy_pick;
    Box *root = nullptr;

    void build(Box *b) override { root = b; render(); }
    void shown() override { load(); }

    bool manual() const { return ip_pick >= 0 ? ip_pick == 1 : pr["manual"].b(); }
    bool dns_custom() const { return dns_pick >= 0 ? dns_pick == 1 : (pr["dns"].is_arr() && pr["dns"].size() > 0); }
    std::string proxy_mode() const { return !proxy_pick.empty() ? proxy_pick : px["mode"].is_str() ? px["mode"].str() : "none"; }

    void load() {
        ctx->call("net.props", Json::arr(), guard([this](const Json &r) {
            if (r.has("error")) return;
            pr = r; read = true; ip_pick = dns_pick = -1; render();
        }));
        ctx->call("net.proxy", Json::arr(), guard([this](const Json &r) { if (!r.has("error")) { px = r; proxy_pick.clear(); render(); } }));
        ctx->call("net.hotspot", Json::arr(), guard([this](const Json &r) { if (!r.has("error")) { hs = r; render(); } }));
    }

    // one answer for every save on this page: ok, a wrong format, or a refusal
    void done(const Json &r, const std::string &ok_t) {
        busy = false;
        if (!r.has("error") && r["ok"].truthy()) ctx->toast(ok_t);
        else if (r["msg"].str() == "format") ctx->toast(tr("입력한 값의 형식이 맞지 않습니다"), "g:cross");
        else ctx->toast(tr("바꾸지 못했습니다"), "g:cross");
        load();
    }
    void save(const std::string &fn, Json args, const std::string &ok_t) {
        if (busy) return;
        busy = true;
        render();
        ctx->call(fn, std::move(args), guard([this, ok_t](const Json &r) { done(r, ok_t); }));
    }

    // a small text field in a control: width, placeholder, text; its text lands in `into` as it is typed
    static TextField *field(float w, const std::string &ph, const std::string &text, std::string *into) {
        auto *f = new TextField(ph);
        f->fixed_w = w;
        f->set_text(text);
        f->changed = [into](const std::string &s) { *into = s; };
        return f;
    }
    Button *save_btn(std::function<void()> f) {
        auto *b = new Button(tr("저장"), std::move(f));
        b->variant = Button::Accent;
        b->set_enabled(!busy);
        return b;
    }

    // the fields' text, kept across a render (render rebuilds the rows)
    std::string f_ip, f_prefix, f_gw, f_dns, f_host, f_port, f_noproxy, f_pac;
    std::string last_conn;

    void render() {
        root->clear();
        bool has = pr.is_obj() && pr["conn"].is_obj();
        std::string conn_name = has ? pr["conn"]["name"].str() : "", uuid = has ? pr["conn"]["uuid"].str() : "";
        if (uuid != last_conn) { last_conn = uuid; f_ip = pr["ip"].str(); f_prefix = pr["prefix"].truthy() ? std::to_string(pr["prefix"].i()) : "24"; f_gw = pr["gateway"].str();
            std::string d; for (size_t k = 0; pr["dns"].is_arr() && k < pr["dns"].size(); k++) d += (k ? ", " : "") + pr["dns"][k].str(); f_dns = d; }
        if (!pr.is_obj() || !pr.has("ip") || f_ip.empty()) { if (f_ip.empty()) f_ip = pr["ip"].str(); }

        if (read && !has) sub_text(root, tr("연결된 Wi-Fi나 이더넷이 없습니다. 연결하면 IP와 DNS를 바꿀 수 있습니다."));

        // ---- IP and DNS of the connection in use
        if (has) {
            root->add<SectionHeader>(arg(tr("IP 설정 · %1"), conn_name));
            SettingsRow *rr = nullptr;
            std::string ipsub = pr["ip"].str().empty() ? "" : arg(tr("지금 IP %1"), pr["ip"].str() + "/" + std::to_string(pr["prefix"].i()));
            dropdown_row(root, tr("IP 할당"), ipsub, "network-wired", {tr("자동 (DHCP)"), tr("수동")}, manual() ? 1 : 0, [this, uuid](int i) {
                if (i == 0) { ip_pick = -1; if (pr["manual"].b()) save("net.set_ipv4", Json::arr({uuid, false}), tr("IP를 자동으로 받습니다")); else render(); }
                else { ip_pick = 1; render(); }
            }, 200, &rr);
            key(rr, "np-ip");
            if (manual()) {
                auto *a = row(root, tr("IP 주소 / 접두사 길이"), "", "network-wired");
                auto *c = new Box(Box::Row, 8);
                c->adopt(field(140, "192.168.0.10", f_ip, &f_ip));
                c->add<Label>("/", 13)->valign = Align::Center;
                c->adopt(field(52, "24", f_prefix, &f_prefix));
                a->set_control(c);
                auto *g = row(root, tr("게이트웨이"), "", "network-wired");
                auto *c2 = new Box(Box::Row, 8);
                c2->adopt(field(140, "192.168.0.1", f_gw, &f_gw));
                c2->adopt(save_btn([this, uuid] {
                    save("net.set_ipv4", Json::arr({uuid, true, sk::strip(f_ip), sk::strip(f_prefix), sk::strip(f_gw)}), tr("IP 주소를 저장했습니다"));
                }));
                g->set_control(c2);
            }
            std::string dnow;
            for (size_t k = 0; pr["dnsNow"].is_arr() && k < pr["dnsNow"].size(); k++) dnow += (k ? ", " : "") + pr["dnsNow"][k].str();
            dropdown_row(root, tr("DNS 서버"), dns_custom() ? "" : dnow.empty() ? tr("네트워크에서 받음") : arg(tr("네트워크에서 받음 · %1"), dnow),
                         "g:web", {tr("자동"), tr("직접 지정")}, dns_custom() ? 1 : 0, [this, uuid](int i) {
                if (i == 0) { dns_pick = -1; if (pr["dns"].is_arr() && pr["dns"].size() > 0) save("net.set_dns", Json::arr({uuid, Json::arr()}), tr("DNS 서버를 자동으로 받습니다")); else render(); }
                else { dns_pick = 1; render(); }
            }, 200, &rr);
            key(rr, "np-dns");
            if (dns_custom()) {
                auto *d = row(root, tr("DNS 주소"), tr("쉼표로 구분, 최대 3개"), "g:web");
                auto *c = new Box(Box::Row, 8);
                c->adopt(field(220, "1.1.1.1, 8.8.8.8", f_dns, &f_dns));
                c->adopt(save_btn([this, uuid] { save("net.set_dns", Json::arr({uuid, f_dns}), tr("DNS 서버를 저장했습니다")); }));
                d->set_control(c);
            }
            SettingsRow *mr = nullptr;
            auto *mt = toggle_row(root, tr("데이터 통신 연결"), tr("데이터 요금이 드는 연결에서 켜면 업데이트 같은 큰 다운로드를 미룹니다"), "g:swap",
                                  [this, uuid](Toggle *, bool on) {
                ctx->call("net.set_metered", Json::arr({uuid, on}), guard([this](const Json &r) {
                    if (!ok(r)) ctx->toast(tr("바꾸지 못했습니다"), "g:cross");
                    load();
                }));
            }, &mr);
            mt->set_checked(pr["metered"].b(), false);
            key(mr, "np-metered");
        }

        // ---- 프록시
        root->add<SectionHeader>(tr("프록시"));
        static const char *modes[] = {"none", "manual", "pac"};
        std::string pm = proxy_mode();
        int mi = pm == "manual" ? 1 : pm == "pac" ? 2 : 0;
        SettingsRow *pr_row = nullptr;
        dropdown_row(root, tr("프록시 서버"), "", "g:web", {tr("사용 안 함"), tr("직접 설정"), tr("자동 구성 스크립트 (PAC)")}, mi, [this](int i) {
            if (i == 0) { proxy_pick.clear(); if (px["mode"].str() != "none") save("net.set_proxy", Json::arr({"none"}), tr("프록시를 껐습니다")); else render(); }
            else { proxy_pick = modes[i]; render(); }
        }, 240, &pr_row);
        key(pr_row, "np-proxy");
        if (pm == "manual") {
            if (f_host.empty()) { f_host = px["host"].str(); f_port = px["port"].str(); f_noproxy = px["noProxy"].str(); }
            auto *a = row(root, tr("주소 / 포트"), "", "g:web");
            auto *c = new Box(Box::Row, 8);
            c->adopt(field(180, "proxy.example.com", f_host, &f_host));
            c->add<Label>(":", 13)->valign = Align::Center;
            c->adopt(field(70, "8080", f_port, &f_port));
            a->set_control(c);
            auto *n = row(root, tr("프록시를 거치지 않을 주소"), "", "g:web");
            auto *c2 = new Box(Box::Row, 8);
            c2->adopt(field(200, "localhost, 127.0.0.1", f_noproxy, &f_noproxy));
            c2->adopt(save_btn([this] { save("net.set_proxy", Json::arr({"manual", f_host, f_port, "", f_noproxy}), tr("프록시를 저장했습니다")); }));
            n->set_control(c2);
        } else if (pm == "pac") {
            if (f_pac.empty()) f_pac = px["pac"].str();
            auto *a = row(root, tr("스크립트 주소"), "", "g:web");
            auto *c = new Box(Box::Row, 8);
            c->adopt(field(260, "http://example.com/proxy.pac", f_pac, &f_pac));
            c->adopt(save_btn([this] { save("net.set_proxy", Json::arr({"pac", "", "", f_pac}), tr("프록시를 저장했습니다")); }));
            a->set_control(c);
        }

        // ---- 모바일 핫스팟
        if (hs["hasWifi"].b()) {
            root->add<SectionHeader>(tr("모바일 핫스팟"));
            SettingsRow *hr = nullptr;
            auto *t = toggle_row(root, tr("모바일 핫스팟"), hs["on"].b() ? arg(tr("켜짐 · 네트워크 이름 %1"), hs["ssid"].str()) : tr("이 PC의 인터넷 연결을 Wi-Fi로 다른 기기와 나눕니다"),
                                 "network-wireless", [this](Toggle *t, bool on) {
                t->set_checked(hs["on"].b(), false);
                if (on) hotspot_dialog(); else save("net.set_hotspot", Json::arr({false}), tr("핫스팟을 껐습니다"));
            }, &hr);
            t->set_checked(hs["on"].b(), false);
            t->set_enabled(!busy);
            key(hr, "np-hotspot");
        }

        root->add<SectionHeader>(tr("고급"));
        auto *adv = row(root, tr("고급 네트워크 설정"), tr("VPN, IPv6, 회사 Wi-Fi(802.1X) 및 기타 옵션"), "configure");
        adv->chevron = true;
        adv->clicked = [this] { ctx->navigate("netadv"); };
        ctx->window()->request_layout();
    }

    void hotspot_dialog() {
        form_dialog(ctx->window(), tr("모바일 핫스팟 켜기"),
                    hs["dropsWifi"].b() ? tr("Wi-Fi 카드가 하나라서 핫스팟이 켜져 있는 동안 지금의 Wi-Fi 연결은 끊깁니다. 이더넷으로 연결된 인터넷을 나눌 때 쓰세요.")
                                        : tr("다른 기기에서 이 네트워크 이름을 찾아 암호로 연결합니다."),
                    tr("켜기"), {{tr("네트워크 이름"), false, hs["ssid"].str()}, {tr("암호 (8자 이상)"), true, ""}},
                    bguard(this, [this](const std::vector<std::string> &v) {
                        if (v[1].size() < 8) { ctx->toast(tr("암호는 8자 이상이어야 합니다"), "g:cross"); return false; }
                        if (busy) return true;
                        save("net.set_hotspot", Json::arr({true, v[0], v[1]}), tr("핫스팟을 켰습니다"));
                        return true;
                    }));
    }
};
} // namespace
DS_SETTINGS_PAGE("netprops", NetPropsPage);
} // namespace ds::settings
