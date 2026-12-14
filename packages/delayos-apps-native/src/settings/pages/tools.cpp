// 하는 일: 설정 › 시스템 › 도구 페이지예요. 시스템 서비스 스위치, DNS 서버, 문제 해결 도구(검사 · 복구 · 잠금 해제 ·
//          키링 · 미러 · 캐시 · 필요 없는 패키지 · 다시 설치), 앱 바로 가기, 고급(CPU 스케줄러 · CPU 보안 보호).
// 부르는 곳: app.cpp 가 registry id "tools" 로 만들어요. 뒷단: sb/tools.cpp (읽기), 바꾸기는 pkexec delay-sys-helper.
// Port of qml/pages/Tools.qml. One job at a time; a repair's output shows in a card under its section.
#include "../s5util.h"
#include "../widgets.h"
#include "core/loop.h"
#include "ui/edit.h"
#include <cstring>
#include <ctime>
#include <map>

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace s5;

constexpr const char *HELPER = "/usr/lib/delayos/delay-sys-helper";
const char *kDnsIds[] = {"auto", "cloudflare", "google", "quad9", "adguard"};
const char *kSchedIds[] = {"bore", "lavd", "bpfland"};

struct Opt { const char *id, *icon, *title, *sub, *unit; };
const Opt kOpts[] = {
    {"psd", "g:web", "브라우저 프로필을 메모리에서 사용 (psd)",
     "브라우저 프로필과 캐시를 RAM에 두고 주기적으로 디스크에 저장합니다. 디스크 쓰기가 줄고 브라우저가 빨라집니다.", ""},
    {"oomd", "g:shield", "메모리 부족 시 자동 정리 (systemd-oomd)",
     "메모리가 바닥나 PC가 멈추기 전에 가장 많이 쓰는 앱을 종료합니다. DelayOS 기본값: 켬", "systemd-oomd"},
    {"bluetooth", "network-bluetooth", "Bluetooth 서비스",
     "Bluetooth 장치를 쓰지 않으면 꺼서 메모리를 아낄 수 있습니다. DelayOS 기본값: 켬", "bluetooth"},
    {"ananicy", "system-run", "프로세스 우선순위 자동 조정 (ananicy-cpp)",
     "게임과 앞에 있는 앱에 CPU와 디스크를 먼저 줍니다. DelayOS 기본값: 켬", "ananicy-cpp"},
};

struct Rep { const char *id, *icon, *title, *cmd, *btn, *ask; };
const Rep kReps[] = {
    {"verify", "system-search", "시스템 파일 검사", "tools-verify", "검사", ""},
    {"sysrepair", "system-software-update", "손상된 시스템 파일 복구", "tools-repair", "복구",
     "검사에서 찾은 손상된 패키지를 다시 설치합니다. 먼저 내려받은 패키지 캐시에서 같은 버전을 찾고, 없으면 인터넷에서 내려받습니다. 앱, 설정, 개인 파일은 그대로 두고 /etc의 바꾼 설정은 지우지 않습니다. 시작 전 상태는 스냅샷으로 남습니다."},
    {"unlock", "object-unlocked", "패키지 데이터베이스 잠금 해제", "tools-unlock", "해제",
     "업데이트가 강제로 중단되어 남은 잠금 파일(/var/lib/pacman/db.lck)을 지웁니다. 패키지 관리자가 실행 중이면 지우지 않습니다."},
    {"keyring", "delayos-sym-key", "패키지 서명 키 다시 설정", "tools-keyring", "다시 설정",
     "pacman 키링을 새로 만들고 설치된 키링(Arch, DelayOS)의 키를 다시 넣은 뒤 최신 키링 패키지를 설치합니다. 실패하면 이전 키링으로 되돌립니다."},
    {"mirrors", "g:swap", "다운로드 미러 순위 다시 매기기", "tools-mirrors", "실행",
     "Arch 미러의 속도를 잰 뒤 빠른 미러마다 실제로 파일을 내려받아 확인하고, 오류(429 등)를 내거나 느린 미러는 빼고 빠른 순서로 미러 목록을 다시 씁니다. 이전 목록은 mirrorlist.delay-bak으로 남습니다."},
    {"cache", "drive-harddisk", "패키지 캐시 정리", "clean-cache", "정리",
     "내려받아 둔 패키지 파일을 모두 지웁니다. 이미 설치된 프로그램에는 영향이 없습니다."},
    {"orphans", "edit-delete", "필요 없는 패키지 제거", "tools-orphans", "제거",
     "다른 패키지를 위해 설치되었지만 이제 아무것도 쓰지 않는 패키지를 제거합니다."},
    {"reinstall", "view-refresh", "모든 패키지 다시 설치", "tools-reinstall", "다시 설치",
     "저장소에서 설치한 모든 패키지를 내려받아 다시 설치합니다(최신 업데이트 포함). 손상된 시스템 파일을 고칠 때만 쓰세요."},
};

std::vector<std::string> helper(std::vector<std::string> a) {
    a.insert(a.begin(), {"pkexec", HELPER});
    return a;
}

// QML Date.toLocaleString with a translated pattern ("M월 d일 HH:mm"): MMM, M, d, HH, mm
std::string fmt_time(long long t, const std::string &pat) {
    time_t tt = time_t(t);
    struct tm lt{};
    localtime_r(&tt, &lt);
    static const char *mon[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    std::string o;
    char b[8];
    for (size_t i = 0; i < pat.size();) {
        auto at = [&](const char *k) { return pat.compare(i, strlen(k), k) == 0; };
        if (at("MMM")) { o += mon[lt.tm_mon]; i += 3; }
        else if (at("HH")) { snprintf(b, sizeof b, "%02d", lt.tm_hour); o += b; i += 2; }
        else if (at("mm")) { snprintf(b, sizeof b, "%02d", lt.tm_min); o += b; i += 2; }
        else if (at("M")) { o += std::to_string(lt.tm_mon + 1); i++; }
        else if (at("d")) { o += std::to_string(lt.tm_mday); i++; }
        else o += pat[i++];
    }
    return o;
}

class ToolsPage : public Page {
public:
    Json st = Json::obj({{"ok", false}, {"opts", Json::obj()}}), det;   // det: tools.details (orphans), null until read
    bool loading = true;
    std::map<std::string, bool> pending;       // option id -> wanted state while its job runs
    std::string job, job_line;                 // "opt-<id>", "dns", "sched", "mitig", "rep-<id>"
    // the repair output card
    std::string out_for, out_title, out_text, out_buf;
    bool out_dirty = false;
    int out_code = -1, flush_timer = -1;

    struct ORow { SettingsRow *row; Toggle *tg; };
    std::map<std::string, ORow> orows;         // psd oomd bluetooth ananicy gaming steamauto
    std::map<std::string, std::pair<SettingsRow *, Button *>> rrows;
    SettingsRow *dns_row = nullptr, *sched_row = nullptr, *mitig_row = nullptr, *store_row = nullptr;
    Dropdown *dns_dd = nullptr, *sched_dd = nullptr;
    Toggle *mitig_tg = nullptr;
    CardBox *out_card = nullptr;
    Spinner *out_spin = nullptr;
    Label *out_head = nullptr;
    Button *out_close = nullptr;
    TextArea *out_area = nullptr;

    ~ToolsPage() override { if (flush_timer >= 0) Loop::get().cancel(flush_timer); }

    Json opt(const std::string &id) const {
        if (st["opts"].has(id)) return st["opts"][id];
        return Json::obj({{"installed", false}, {"enabled", false}, {"active", false}, {"available", false}});
    }
    bool shown_state(const std::string &id) const {
        auto p = pending.find(id);
        if (p != pending.end()) return p->second;
        if (id == "gaming") return st["gaming"].truthy();
        if (id == "steamauto") return st["steamAuto"].truthy();
        return opt(id)["enabled"].truthy();
    }

    SettingsRow *opt_row(Box *b, const std::string &id, const std::string &icon, const std::string &title, const std::string &sub) {
        SettingsRow *r = nullptr;
        Toggle *t = toggle_row(b, title, sub, icon, [this, id](Toggle *, bool on) { toggle(id, on); sync(); }, &r);
        key(r, "t-" + id);
        orows[id] = {r, t};
        return r;
    }

    void build(Box *b) override {
        b->add<SectionHeader>(tr("시스템 옵션"));
        for (auto &o : kOpts) opt_row(b, o.id, o.icon, tr(o.title), tr(o.sub));
        SettingsRow *r = nullptr;
        dns_dd = dropdown_row(b, tr("DNS 서버"), "", "delayos-sym-globe",
                              {tr("자동 (DHCP)"), "Cloudflare (1.1.1.1)", "Google (8.8.8.8)", "Quad9 (9.9.9.9)", "AdGuard (94.140.14.14)"}, 0,
                              [this](int i) { set_dns(i); }, 200, &dns_row);
        key(dns_row, "t-dns");

        b->add<SectionHeader>(tr("문제 해결"));
        for (auto &p : kReps) {
            auto *row = s5::row(b, tr(p.title), "", p.icon);
            key(row, std::string("t-") + p.id);
            const Rep *rp = &p;
            auto *btn = new Button(tr(p.btn), [this, rp] { if (std::string(rp->id) == "verify") repair(*rp); else ask(*rp); });
            row->set_control(btn);
            rrows[p.id] = {row, btn};
        }
        // live output of the running (or last) repair
        out_card = b->add<CardBox>(Box::Column, 8);
        out_card->pad[0] = 14; out_card->pad[1] = 14; out_card->pad[2] = 14; out_card->pad[3] = 18;
        auto *hd = out_card->add<Box>(Box::Row, 8);
        out_spin = hd->add<Spinner>(12);
        out_spin->valign = Align::Center;
        out_head = hd->add<Label>("", 12, Weight::SemiBold);
        out_head->stretch = 1;
        out_head->valign = Align::Center;
        out_close = hd->add<Button>(tr("닫기"), [this] { out_for.clear(); sync(); });
        out_close->variant = Button::Ghost;
        out_area = out_card->add<TextArea>();
        out_area->read_only = true;
        out_area->mono = true;
        out_area->framed = false;
        out_area->font_size = 12;
        out_card->set_visible(false);

        b->add<SectionHeader>(tr("앱"));
        store_row = s5::row(b, tr("딜레이스토어"), tr("앱 찾기, 설치, 업데이트"), "g:bag");
        key(store_row, "t-store");
        store_row->chevron = true;
        store_row->clicked = [] { sk::detach({"delay-store"}); };
        r = s5::row(b, tr("업데이트 및 드라이버"), tr("시스템 업데이트, 커널, 그래픽 드라이버"), "g:package");
        key(r, "t-update");
        r->chevron = true;
        r->clicked = [this] { ctx->navigate("update"); };
        opt_row(b, "gaming", "g:gamepad", tr("게임 모드"), "");
        opt_row(b, "steamauto", "g:gamepad", tr("Steam 게임 자동 최적화"), "");

        b->add<SectionHeader>(tr("고급"));
        sched_dd = dropdown_row(b, tr("CPU 스케줄러 (실험)"), "", "speedometer",
                                {tr("BORE (기본, 권장)"), tr("scx_lavd (실험)"), tr("scx_bpfland (실험)")}, 0, [this](int i) { set_sched(i); },
                                200, &sched_row);
        key(sched_row, "t-sched");
        mitig_tg = toggle_row(b, tr("CPU 보안 보호"), "", "g:shield", [this](Toggle *, bool on) { set_mitig(on); }, &mitig_row);
        key(mitig_row, "t-mitig");
        sync();
    }

    void shown() override { load(); }

    // two calls side by side: the switches get their state from the fast one (about 8 ms)
    void load() {
        ctx->call("tools.status", Json::arr(), guard([this](const Json &r) { loading = false; if (!r.has("error")) st = r; sync(); }));
        ctx->call("tools.details", Json::arr(), guard([this](const Json &r) { if (!r.has("error")) det = r; sync(); }));
    }
    void reload_status(std::function<void()> after) {
        ctx->call("tools.status", Json::arr(), guard([this, after](const Json &r) { if (!r.has("error")) st = r; if (after) after(); sync(); }));
    }

    // ---- state -> rows (the QML bindings)
    void sync() {
        bool idle = job.empty();
        for (auto &o : kOpts) {
            auto &w = orows[o.id];
            Json op = opt(o.id);
            bool busy_now = sk::starts(job, std::string("opt-") + o.id);
            std::string sub = tr(o.sub);
            w.row->set_subtitle(busy_now ? (job_line.empty() ? tr("바꾸는 중…") : job_line)
                                : loading ? sub
                                : !op["installed"].truthy() && !op["available"].truthy() ? tr("설치되어 있지 않습니다")
                                : !op["installed"].truthy() ? sub + tr(" · 켜면 설치합니다")
                                : std::string(o.id) == "bluetooth" && op["enabled"].truthy() && !op["active"].truthy() ? sub + tr(" · 지금은 어댑터가 없습니다")
                                : sub);
            w.tg->set_enabled(!loading && idle && (op["installed"].truthy() || op["available"].truthy()));
            w.tg->set_checked(shown_state(o.id), false);
        }
        dns_row->set_subtitle(job == "dns" ? (job_line.empty() ? tr("바꾸는 중…") : job_line)
                                           : tr("모든 네트워크 연결에 쓸 DNS 서버. 자동은 공유기(DHCP)가 알려 주는 서버를 씁니다."));
        dns_dd->set_enabled(!loading && idle);
        dns_dd->set_current(dns_index());
        for (auto &p : kReps) {
            auto &w = rrows[p.id];
            bool running = job == std::string("rep-") + p.id;
            w.first->set_subtitle(running ? (job_line.empty() ? tr("실행하는 중…") : job_line) : rep_sub(p.id));
            w.second->set_enabled(idle && rep_ok(p.id));
        }
        out_card->set_visible(!out_for.empty());
        if (!out_for.empty()) {
            out_spin->set_visible(out_code < 0);
            out_head->tone = out_code > 0 ? Tone::Danger : Tone::Primary;
            out_head->set_text(out_title + " · " + (out_code < 0 ? tr("실행 중") : out_code == 0 ? tr("완료") : tr("실패 (종료 코드 ") + std::to_string(out_code) + ")"));
            out_close->set_visible(out_code >= 0);
        }
        store_row->set_visible(!(st.has("store") && !st["store"].truthy()));
        // gaming / Steam auto (no available/installed: their own tools)
        auto &g = orows["gaming"];
        g.row->set_visible(!(st.has("gamingCli") && !st["gamingCli"].truthy()));
        g.row->set_subtitle(job == "opt-gaming" ? tr("바꾸는 중…") : tr("최고 성능 전원 모드, GPU·전력 설정, 효과와 백그라운드 작업 멈춤 (제어 센터에서도 켤 수 있음)"));
        g.tg->set_enabled(!loading && idle);
        g.tg->set_checked(shown_state("gaming"), false);
        auto &s = orows["steamauto"];
        s.row->set_visible(st["steamAutoCli"].truthy());
        s.row->set_subtitle(job == "opt-steamauto" ? tr("바꾸는 중…") : tr("시작 옵션이 빈 게임에 게임 모드·저지연 자동 적용 (Steam이 꺼져 있을 때)"));
        s.tg->set_enabled(!loading && idle);
        s.tg->set_checked(shown_state("steamauto"), false);
        // advanced
        sched_row->set_visible(st["schedExt"].truthy());
        sched_row->set_subtitle(job == "sched" ? (job_line.empty() ? tr("바꾸는 중…") : job_line)
                                               : tr("기본값은 커널의 BORE입니다. sched-ext 스케줄러는 일부 하드웨어에서 도움이 될 수 있지만 테스트에서는 더 나빴습니다."));
        sched_dd->set_enabled(!loading && idle);
        sched_dd->set_current(sched_index());
        bool mnext = !(st.has("mitigNext") && !st["mitigNext"].truthy());
        mitig_row->set_visible(st["mitigCan"].truthy());
        mitig_row->set_subtitle(job == "mitig" ? (job_line.empty() ? tr("바꾸는 중…") : job_line)
                                : (mnext ? std::string() : tr("꺼짐 · "))
                                  + tr("끄면 CPU 보안 보호가 꺼집니다. 더 빠르지만 덜 안전합니다. 공용 PC나 인터넷 뱅킹을 하는 PC에서는 권장하지 않습니다.")
                                  + (st.has("mitigRunning") && st["mitigRunning"].truthy() != mnext ? tr(" (다시 시작하면 적용)") : std::string()));
        mitig_tg->set_enabled(!loading && idle);
        mitig_tg->set_checked(mnext, false);
    }
    int dns_index() const {
        std::string d = st["dns"].s().empty() ? "auto" : st["dns"].s();
        for (int i = 0; i < 5; i++) if (d == kDnsIds[i]) return i;
        return 0;
    }
    int sched_index() const {
        std::string d = st["sched"].s().empty() ? "bore" : st["sched"].s();
        for (int i = 0; i < 3; i++) if (d == kSchedIds[i]) return i;
        return 0;
    }
    bool rep_ok(const std::string &id) const {
        if (loading || !st["ok"].truthy()) return false;
        if (id == "unlock") return st["lock"].truthy() && !st["pacmanRunning"].truthy();
        if (id == "orphans") return det.is_obj() && det["orphans"].size() > 0;
        if (id == "cache") return st["cacheBytes"].i() > 0;
        if (id == "sysrepair") {
            const Json &f = st["sysfiles"];
            return f.is_obj() && (f["damaged"].i() > 0 || f["db"].i() > 0 || (f.has("keyring") && f["keyring"].s() != "ok"));
        }
        return true;
    }
    std::string rep_sub(const std::string &id) const {
        if (loading) return tr("확인하는 중…");
        const Json &f = st["sysfiles"];
        std::string pk = std::to_string(st["packages"].i());
        if (id == "verify") {
            if (!f.is_obj() || !f["checked"].i())
                return tr("누락되었거나 바뀐 시스템 파일, 패키지 데이터베이스, 서명 키를 검사합니다. 설치된 패키지 ") + pk + tr("개 · 1~2분 걸리고 아무것도 바꾸지 않습니다");
            if (f["damaged"].i() == 0 && f["db"].i() == 0 && f["keyring"].s() == "ok")
                return tr("마지막 검사: 이상 없음 (") + fmt_time(f["checked"].i(), tr("M월 d일 HH:mm")) + ")";
            return tr("마지막 검사: 손상된 패키지 ") + std::to_string(f["damaged"].i()) + tr("개 (파일 ") + std::to_string(f["files"].i()) + tr("개)")
                   + (f["db"].i() ? tr(" · 데이터베이스 항목 ") + std::to_string(f["db"].i()) + tr("개") : std::string())
                   + (f["keyring"].s() != "ok" ? tr(" · 서명 키") : std::string());
        }
        if (id == "sysrepair")
            return rep_ok("sysrepair") ? tr("검사에서 찾은 문제를 고칩니다. 캐시에서 먼저, 없으면 인터넷에서 받습니다. 앱과 설정은 그대로 둡니다")
                                       : tr("먼저 '시스템 파일 검사'를 실행하세요. 문제가 있을 때만 켜집니다");
        if (id == "unlock")
            return !st["lock"].truthy() ? tr("잠금 파일 없음 · 정상")
                   : st["pacmanRunning"].truthy() ? tr("패키지 관리자가 실행 중입니다. 끝날 때까지 기다리세요.")
                   : tr("잠금 파일이 남아 있습니다. 업데이트나 설치가 '데이터베이스를 잠글 수 없음' 오류로 실패하면 해제하세요.");
        if (id == "keyring") {
            std::string k;
            for (size_t i = 0; i < st["keyrings"].size(); i++) k += (i ? ", " : "") + st["keyrings"][i].s();
            return tr("'서명이 올바르지 않음' 오류로 업데이트가 안 될 때 · 키링: ") + k;
        }
        if (id == "mirrors")
            return tr("업데이트 내려받기가 느릴 때 · ") + (!st["mirrorTool"].s().empty() ? st["mirrorTool"].s() + tr(" 사용") : tr("rate-mirrors(약 6 MB)를 설치해서 사용"));
        if (id == "cache") return tr("내려받은 패키지 파일 ") + st["cache"].s() + tr(" · 최신 파일 하나만 남깁니다");
        if (id == "orphans")
            return !det.is_obj() ? tr("확인하는 중…")
                   : det["orphans"].size() ? tr("아무것도 쓰지 않는 패키지 ") + std::to_string(det["orphans"].size()) + tr("개") : tr("필요 없는 패키지가 없습니다");
        if (id == "reinstall") return tr("시스템 파일이 손상되었을 때만 · 설치된 패키지 ") + pk + tr("개 · 시간이 오래 걸립니다");
        return "";
    }

    // ---- jobs
    void spawn(const std::string &id, std::vector<std::string> argv) {
        job = id;
        job_line.clear();
        bool rep = sk::starts(id, "rep-");
        ctx->spawn("tools-" + id, std::move(argv), guard([this, rep](std::string_view l) {
            job_line = std::string(l);
            if (rep) {
                // the log is handed to the card at most every 50 ms (one layout per flush, not per pacman line)
                std::string &cur = out_dirty ? out_buf : out_text;
                std::string t = cur + (cur.empty() ? "" : "\n") + std::string(l);
                if (t.size() > 20000) t = t.substr(t.size() - 16000);
                out_buf = std::move(t);
                out_dirty = true;
                if (flush_timer < 0) flush_timer = Loop::get().after(50, guard([this] { flush_timer = -1; flush(); }));
            }
            sync();
        }), guard([this](int rc) { done(rc); }));
        sync();
    }
    void flush() {
        if (flush_timer >= 0) { Loop::get().cancel(flush_timer); flush_timer = -1; }
        if (!out_dirty) return;
        out_text = out_buf;
        out_buf.clear();
        out_dirty = false;
        show_out();
    }
    void show_out() {
        out_area->set_text(out_text.empty() ? "…" : out_text);
        size_t lines = std::count(out_text.begin(), out_text.end(), '\n') + 1;
        out_area->fixed_h = std::min(180.f, float(lines) * 17 + 4);
        out_area->go_to(out_area->text().size());
        out_card->relayout();
    }
    void done(int code) {
        flush();
        std::string j = job;
        job.clear();
        bool cancelled = Ctx::cancelled(code);
        // psd is two steps: after the package is installed, the service is turned on
        if (j == "opt-psd-install" && code == 0) { load(); spawn("opt-psd", {"systemctl", "--user", "enable", "--now", "psd.service"}); return; }
        if (sk::starts(j, "rep-")) out_code = code;
        if (sk::starts(j, "opt-")) {
            std::string oid = j.substr(4);
            if (sk::ends(oid, "-install")) oid = oid.substr(0, oid.size() - 8);
            if (oid == "steamauto" && !job_line.empty()) ctx->toast(job_line, code == 0 ? "g:check" : "g:cross");
            else if (code != 0 && !cancelled) ctx->toast(tr("설정을 바꾸지 못했습니다"), "g:cross");
            reload_status([this, oid] { pending.erase(oid); });
            sync();
            return;
        }
        if (j == "sched" || j == "mitig") {
            if (code == 0) ctx->toast(j == "mitig" ? tr("PC를 다시 시작하면 적용됩니다") : tr("CPU 스케줄러를 바꿨습니다"), "g:check");
            else if (!cancelled) ctx->toast(tr("설정을 바꾸지 못했습니다"), "g:cross");
            reload_status({});
            sync();
            return;
        }
        if (j == "dns") {
            if (code == 0) ctx->toast(tr("DNS 서버를 바꿨습니다"));
            else if (!cancelled) ctx->toast(tr("DNS 서버를 바꾸지 못했습니다"), "g:cross");
            reload_status({});
            sync();
            return;
        }
        if (cancelled) { out_for.clear(); load(); sync(); return; }
        ctx->toast(code == 0 ? tr("완료했습니다") : tr("작업을 완료하지 못했습니다"), code == 0 ? "g:check" : "g:cross");
        load();
        sync();
    }

    void toggle(const std::string &id, bool on) {
        if (!job.empty()) return;
        pending[id] = on;
        if (id == "psd") {
            if (on && !opt("psd")["installed"].truthy()) spawn("opt-psd-install", helper({"install", "profile-sync-daemon"}));
            else spawn("opt-psd", {"systemctl", "--user", on ? "enable" : "disable", "--now", "psd.service"});
        } else if (id == "gaming") spawn("opt-gaming", {"/usr/local/bin/delay-gamemode", on ? "on" : "off"});
        else if (id == "steamauto") spawn("opt-steamauto", {"/usr/bin/delay-steam-launch", on ? "on" : "off"});
        else {
            for (auto &o : kOpts) if (id == o.id) spawn("opt-" + id, helper({"tools-service", o.unit, on ? "on" : "off"}));
        }
    }
    void set_dns(int i) {
        if (!job.empty() || i == dns_index()) { sync(); return; }
        spawn("dns", helper({"tools-dns", kDnsIds[i]}));
    }
    void set_sched(int i) {
        if (!job.empty() || i == sched_index()) { sync(); return; }
        spawn("sched", helper({"cpu-scheduler", kSchedIds[i]}));
    }
    void set_mitig(bool on) {
        if (!job.empty()) { sync(); return; }
        spawn("mitig", helper({"mitigations", on ? "on" : "off"}));
    }

    Json orph_list;   // the orphans listed in the dialog
    void repair(const Rep &r, const Json &orph = Json()) {
        if (flush_timer >= 0) { Loop::get().cancel(flush_timer); flush_timer = -1; }
        out_buf.clear();
        out_dirty = false;
        out_for = r.id;
        out_title = tr(r.title);
        out_text.clear();
        out_code = -1;
        show_out();
        std::vector<std::string> a{r.cmd};
        if (std::string(r.id) == "orphans")
            for (size_t i = 0; i < orph.size(); i++) a.push_back(orph[i]["name"].s());
        spawn(std::string("rep-") + r.id, helper(a));
    }

    // the confirmation: reinstall and orphans read their list / dry run first (the button shows it is busy)
    void ask(const Rep &r) {
        if (!job.empty()) return;
        std::string id = r.id;
        if (id == "reinstall" || id == "orphans") {
            auto *btn = rrows[id].second;
            btn->set_enabled(false);
            ctx->call(id == "reinstall" ? "tools.reinstall_preview" : "tools.orphans", Json::arr(), guard([this, &r, btn](const Json &p) {
                btn->set_enabled(job.empty());
                confirm(r, p.has("error") ? Json() : p);
            }));
            return;
        }
        confirm(r, Json());
    }
    void confirm(const Rep &r, const Json &p) {
        std::string id = r.id;
        std::string text = tr(r.ask);
        if (id == "mirrors" && st["mirrorTool"].s().empty()) text += tr(" 먼저 rate-mirrors(약 6 MB)를 설치합니다.");
        Widget *extra = nullptr;
        Json orph;
        if (id == "reinstall") {
            auto *w = new CardBox(Box::Column, 4);
            w->padding(12);
            auto *h = w->add<Label>(tr("주의"), 13, Weight::SemiBold);
            h->tone = Tone::Danger;
            auto *l1 = w->add<Label>(tr("· 끝날 때까지 PC를 끄거나 네트워크를 끊지 마세요. 중간에 끊기면 시스템이 시작되지 않을 수 있습니다.\n· 노트북은 전원을 연결하세요.\n· 시스템 스냅샷이 켜져 있으면 시작 전 상태가 자동으로 저장됩니다(복구 › 시스템 스냅샷)."), 12);
            l1->wrap = true;
            std::string pv = !p.is_obj() ? tr("미리 확인하는 중…")
                             : tr("다시 설치할 패키지 ") + std::to_string(p["count"].i()) + tr("개 · 내려받을 크기 최대 ") + (p["size"].s().empty() ? tr("알 수 없음") : p["size"].s())
                               + (p["foreign"].i() ? tr(" · 저장소에 없거나 버전이 다른 패키지 ") + std::to_string(p["foreign"].i()) + tr("개는 그대로 둡니다(낮은 버전으로 바꾸지 않음)") : std::string());
            auto *l2 = w->add<Label>(pv, 12);
            l2->wrap = true;
            l2->tone = Tone::Secondary;
            extra = w;
        } else if (id == "orphans") {
            orph = p.is_obj() ? p["orphans"] : Json::arr();
            std::string names;
            size_t n = orph.size();
            for (size_t i = 0; i < n && i < 40; i++) names += (i ? ", " : "") + orph[i]["name"].s();
            auto *l = new Label(n == 0 ? tr("필요 없는 패키지가 없습니다.")
                                       : std::to_string(n) + tr("개: ") + names + (n > 40 ? tr(" 외 ") + std::to_string(n - 40) + tr("개") : std::string()), 12);
            l->wrap = true;
            extra = l;
        }
        bool danger = id == "reinstall";
        const Rep *rp = &r;
        auto *d = Dialog::open(ctx->window(), tr(r.title) + (danger ? "?" : ""), text, {tr(r.btn), tr("취소")},
                               guard([this, rp, orph](int i) {
                                   if (i != 0 || !job.empty()) return;
                                   if (std::string(rp->id) == "orphans" && orph.size() == 0) return;
                                   repair(*rp, orph);
                               }), 0, 1, extra);
        d->width = 460;
    }
};

DS_SETTINGS_PAGE("tools", ToolsPage);
} // namespace
} // namespace ds::settings
