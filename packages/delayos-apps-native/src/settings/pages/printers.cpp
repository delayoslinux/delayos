// 하는 일: 프린터 페이지예요. 프린터 찾아 추가, 기본값 정하기, 테스트 페이지, 대기열 비우기, 제거와 스캐너 목록을 보여 줘요.
// 부르는 곳: app.cpp 가 registry id "printers" 로 만들어요. 뒷단: sb/printers.cpp (printers.state/discover/add/…).
// Port of qml/pages/Printers.qml.
#include "../s5util.h"
#include <set>

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace s5;

class PrintersPage : public Page {
public:
    Label *nocups = nullptr, *noprn = nullptr, *noscan = nullptr;
    Box *add_box = nullptr, *found_box = nullptr, *prn_box = nullptr, *scan_box = nullptr, *rel_box = nullptr;
    SectionHeader *prn_head = nullptr, *scan_head = nullptr, *rel_head = nullptr;
    SettingsRow *add_row = nullptr;
    Button *add_btn = nullptr;
    Json st, found, scan;
    bool searching = false, searched = false;
    std::string busy;
    std::set<std::string> open;

    void build(Box *b) override {
        nocups = sub_text(b, tr("인쇄 서비스(CUPS)가 설치되어 있지 않아 프린터를 쓸 수 없습니다."));
        add_box = b->add<Box>(Box::Column, 4);
        add_row = row(add_box, tr("프린터 또는 스캐너 추가"), "", "printer");
        key(add_row, "pr-add");
        add_btn = new Button(tr("장치 추가"), [this] { discover(); });
        add_btn->variant = Button::Accent;
        add_row->set_control(add_btn);
        found_box = add_box->add<Box>(Box::Column, 4);

        prn_head = b->add<SectionHeader>(tr("프린터"));
        noprn = sub_text(b, tr("추가된 프린터가 없습니다. '장치 추가'를 눌러 프린터를 찾으세요."));
        prn_box = b->add<Box>(Box::Column, 4);

        scan_head = b->add<SectionHeader>(tr("스캐너"));
        noscan = sub_text(b, tr("연결된 스캐너가 없습니다."));
        scan_box = b->add<Box>(Box::Column, 4);

        rel_head = b->add<SectionHeader>(tr("관련 설정"));
        rel_box = b->add<Box>(Box::Column, 4);
        auto *r = row(rel_box, tr("고급 프린터 설정"), tr("드라이버를 직접 골라 프린터 추가"), "configure");
        r->chevron = true;
        r->clicked = [] { sk::detach({"system-config-printer"}); };
        render();
    }

    void shown() override { load(); }

    void load() {
        ctx->call("printers.state", Json::arr(), guard([this](const Json &r) {
            if (r.has("error")) return;
            st = r;
            render();
            if (r["sane"].b())
                ctx->call("printers.scanners", Json::arr(), guard([this](const Json &s) { if (!s.has("error")) { scan = s; render(); } }));
        }));
    }

    void discover() {
        if (searching) return;
        searching = true;
        render();
        ctx->call("printers.discover", Json::arr(), guard([this](const Json &r) {
            searching = false; searched = true;
            found = (!r.has("error") && r["devices"].is_arr()) ? r["devices"] : Json::arr();
            render();
        }));
    }

    // one action on a printer: busy mark, toast on the answer, reload
    void act(const std::string &kind, const std::string &fn, const std::string &name, const std::string &ok_t, const std::string &fail_t) {
        busy = kind + ":" + name;
        render();
        ctx->call(fn, Json::arr({name}), guard([this, ok_t, fail_t](const Json &r) {
            busy.clear();
            if (!r.has("error") && r["ok"].truthy()) { if (!ok_t.empty()) ctx->toast(ok_t, "g:check"); }
            else if (!r["cancelled"].truthy()) ctx->toast(fail_t, "g:cross");   // password prompt closed: nothing to say
            load();
        }));
    }

    void add_dev(const Json &d) {
        std::string uri = d["uri"].str(), name = d["name"].str(), kind = d["kind"].str();
        busy = "add:" + uri;
        render();
        ctx->call("printers.add", Json::arr({uri, name, d["id"].str()}), guard([this, uri, name, kind](const Json &r) {
            busy.clear();
            if (!r.has("error") && r["ok"].truthy()) {
                ctx->toast(arg(tr("%1을(를) 추가했습니다"), name), "g:check");
                Json keep = Json::arr();
                for (size_t k = 0; k < found.size(); k++) if (found[k]["uri"].str() != uri) keep.push(found[k]);
                found = keep;
            } else if (!r["cancelled"].truthy())
                ctx->toast(r["noDriver"].truthy() && kind == "usb" ? tr("이 프린터에 맞는 드라이버를 찾지 못했습니다. 고급 프린터 설정에서 추가하세요.")
                                                                    : tr("프린터를 추가하지 못했습니다"), "g:cross");
            load();
        }));
    }

    std::string state_text(const Json &p) {
        std::string s = p["state"].str();
        std::string t = s == "printing" ? tr("인쇄 중") : s == "stopped" ? tr("일시 중지됨") : tr("준비됨");
        if (p["jobs"].i() > 0) t += " · " + arg(tr("대기 중인 문서 %1개"), p["jobs"].i());
        if (p["name"].str() == st["default"].str()) t = tr("기본값") + " · " + t;
        return t;
    }

    void line(Box *c, const std::string &k, const std::string &v) {
        if (v.empty()) return;
        auto *r = c->add<Box>(Box::Row, 12);
        auto *kl = r->add<Label>(k, 13);
        kl->tone = Tone::Secondary; kl->fixed_w = 110; kl->valign = Align::Start;
        auto *vl = r->add<Label>(v, 13);
        vl->wrap = true; vl->stretch = 1;
    }

    void render() {
        bool cups = st.is_obj() ? (!st.has("cups") || st["cups"].b()) : true;
        nocups->set_visible(!cups);
        add_box->set_visible(cups); prn_head->set_visible(cups); rel_head->set_visible(cups); rel_box->set_visible(cups);
        Json prs = st.is_obj() && st["printers"].is_arr() ? st["printers"] : Json::arr();
        noprn->set_visible(cups && prs.size() == 0);
        prn_box->set_visible(cups);

        add_row->set_subtitle(searching ? tr("네트워크와 USB에서 프린터를 찾는 중…")
                              : searched && (!found.is_arr() || found.size() == 0) ? tr("새 프린터를 찾지 못했습니다. 프린터가 켜져 있고 같은 네트워크에 있는지 확인하세요.") : "");
        add_btn->set_text(searching ? tr("찾는 중…") : tr("장치 추가"));
        add_btn->set_enabled(!searching);

        found_box->clear();
        for (size_t k = 0; found.is_arr() && k < found.size(); k++) {
            Json d = found[k];
            std::string kind = d["kind"].str(), make = d["make"].str();
            std::string sub = (kind == "usb" ? tr("USB") : tr("네트워크")) + (!make.empty() && make != d["name"].str() ? " · " + make : "")
                              + (d["driverless"].truthy() ? " · " + tr("드라이버 필요 없음") : "");
            auto *r = row(found_box, d["name"].str(), sub, kind == "usb" ? "drive-removable-media-usb" : "network-wired");
            auto *bt = new Button(busy == "add:" + d["uri"].str() ? tr("추가 중…") : tr("추가"), [this, d] { add_dev(d); });
            bt->set_enabled(busy.empty());
            r->set_control(bt);
        }

        prn_box->clear();
        for (size_t k = 0; k < prs.size(); k++) printer(prs[k]);

        bool sane = scan.is_obj() && scan["sane"].b();
        Json sd = sane && scan["devices"].is_arr() ? scan["devices"] : Json::arr();
        scan_head->set_visible(sane);
        noscan->set_visible(sane && sd.size() == 0);
        scan_box->clear();
        for (size_t k = 0; k < sd.size(); k++) row(scan_box, sd[k]["name"].str(), sd[k]["type"].str(), "scanner");
        ctx->window()->request_layout();
    }

    void printer(const Json &p) {
        std::string n = p["name"].str(), title = p["desc"].str().empty() ? n : p["desc"].str();
        auto *ex = prn_box->add<Expander>(title, state_text(p), "printer", open.count(n) > 0);
        auto old = ex->head->clicked;
        ex->head->clicked = [this, ex, n, old] { if (old) old(); if (ex->head->expanded) open.insert(n); else open.erase(n); };
        Box *body = ex->body;
        auto *r1 = body->add<Box>(Box::Row, 8);
        auto *r2 = body->add<Box>(Box::Row, 8);
        bool idle = busy.empty();
        if (n != st["default"].str()) {
            auto *b = r1->add<Button>(tr("기본값으로 설정"), [this, n, title] {
                act("def", "printers.set_default", n, arg(tr("%1을(를) 기본 프린터로 정했습니다"), title), tr("기본 프린터를 바꾸지 못했습니다")); });
            b->set_enabled(idle);
        }
        r1->add<Button>(tr("테스트 페이지 인쇄"), [this, n] {
            act("test", "printers.test_page", n, tr("테스트 페이지를 보냈습니다"), tr("테스트 페이지를 보내지 못했습니다")); })->set_enabled(idle);
        r2->add<Button>(tr("인쇄 대기열 비우기"), [this, n] {
            act("clear", "printers.clear_queue", n, tr("인쇄 대기열을 비웠습니다"), tr("인쇄 대기열을 비우지 못했습니다")); })->set_enabled(idle && p["jobs"].i() > 0);
        r2->add<Button>(tr("제거"), [this, n, title] {
            Dialog::open(ctx->window(), arg(tr("%1 제거"), title), tr("이 프린터를 제거하면 대기 중인 문서도 같이 지워집니다."),
                         {tr("제거"), tr("취소")}, guard([this, n](int i) {
                             if (i == 0) act("rm", "printers.remove", n, tr("프린터를 제거했습니다"), tr("프린터를 제거하지 못했습니다"));
                         }), 0, 1);
        })->set_enabled(idle);
        std::string reason = p["reason"].str();
        line(body, tr("상태"), p["state"].str() == "stopped" && !reason.empty() ? tr("일시 중지됨") + " · " + reason : "");
        line(body, tr("이름"), n);
        line(body, tr("위치"), p["location"].str());
        line(body, tr("연결"), p["uri"].str());
    }
};
} // namespace
DS_SETTINGS_PAGE("printers", PrintersPage);
} // namespace ds::settings
