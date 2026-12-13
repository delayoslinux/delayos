// 하는 일: 설정 › 앱 호환성 페이지예요. 딜레이엔진(Windows 프로그램), 안티치트(EAC) 준비 상태 8개 항목, Android 앱,
//          Mac 앱 안내, 다른 Linux 시스템의 앱. 지원을 한 번 클릭으로 설치해요 (pkexec delay-sys-helper install / proton-install).
// 부르는 곳: app.cpp 가 registry id "appsupport" 로 만들어요. 뒷단: sb/appstatus.cpp (appsupport.status / eac, pkgs.support_add).
// Port of qml/pages/AppSupport.qml.
#include "../s5util.h"
#include "../widgets.h"
#include "ui/portal.h"
#include "ui/theme.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace s5;

constexpr const char *HELPER = "/usr/lib/delayos/delay-sys-helper";

Color st_color(const std::string &st) {
    const auto &t = theme::get();
    return st == "ok" ? t.success() : st == "warn" || st == "pending" ? Color::rgb(0xE6A817) : st == "fail" ? Color::rgb(0xE5484D) : t.text3();
}

// the 18 px round status mark of one anti-cheat check
class StatusDot : public Widget {
public:
    std::string st;
    explicit StatusDot(std::string s) : st(std::move(s)) { fixed_w = fixed_h = 18; valign = Align::Start; }
    void paint(Canvas &c, const Rect &) override {
        Color col = st_color(st);
        c.round(rect, 9, col.with_alpha(.18f));
        std::string g = st == "ok" || st == "warn" ? "g:check" : st == "fail" ? "g:cross" : st == "pending" ? "clock" : "list-remove";
        draw_tinted(c, g, rect.x + 3.5f, rect.y + 3.5f, 11, col);
    }
};

// one anti-cheat check: the mark, then its name and (failed) how to fix it, 232 px wide (QML Row 260: 18 + 10 + 232).
// Its own measure: a Box row measured the wrapping texts at the full width (the next line overlapped them).
class EacCell : public Widget {
public:
    Label *title, *fix;
    StatusDot *dot;
    EacCell(const std::string &st, const std::string &t, const std::string &f) {
        dot = add<StatusDot>(st);
        title = add<Label>(t, 13);
        title->wrap = true;
        fix = add<Label>(f, 12);
        fix->tone = Tone::Secondary;
        fix->wrap = true;
        fix->max_lines = 3;
        fix->set_visible(!f.empty());
    }
    float fix_h() const { return fix->visible ? preferred(fix, 232).h : 0; }
    Size measure(float) override { return {260, std::max(18.f, preferred(title, 232).h + fix_h())}; }
    void arrange() override {
        dot->place({rect.x, rect.y, 18, 18});
        float th = preferred(title, 232).h;
        title->place({rect.x + 28, rect.y, 232, th});
        if (fix->visible) fix->place({rect.x + 28, rect.y + th, 232, fix_h()});
    }
};

class AppSupportPage : public Page {
public:
    Json st = Json::obj({{"windows", Json::obj()}, {"android", Json::obj()}, {"mac", Json::obj()}, {"linux", Json::obj({{"boxes", Json::arr()}})}});
    Json eac = Json::obj({{"items", Json::arr()}, {"ready", false}, {"playable", false}, {"mock", true}, {"state", ""}});
    std::string job, job_line;

    SettingsRow *win_row = nullptr, *winfolder = nullptr, *wincfg = nullptr, *winmode = nullptr;
    Label *win_line = nullptr;
    Button *win_btn = nullptr;
    Expander *eac_x = nullptr;
    Label *eac_next = nullptr, *eac_hint = nullptr;
    Box *eac_grid = nullptr, *eac_act = nullptr;
    Button *eac_btn = nullptr;
    SettingsRow *and_row = nullptr, *apk_row = nullptr, *lnx_row = nullptr, *adv_row = nullptr;
    Button *and_inst = nullptr, *and_open = nullptr, *lnx_inst = nullptr, *lnx_store = nullptr;
    Label *lnx_line = nullptr;

    static Label *job_label() {
        auto *l = new Label("", 12);
        l->tone = Tone::Secondary;
        l->fixed_w = 220;
        l->max_lines = 1;
        l->text_align = Align::End;
        l->valign = Align::Center;
        return l;
    }

    void build(Box *b) override {
        // ---- Windows
        auto *wh = b->add<SectionHeader>(tr("Windows 프로그램"));
        key(wh, "windows");
        win_row = row(b, tr("딜레이엔진"), "", "window-duplicate");
        auto *wc = new Box(Box::Row, 8);
        win_line = static_cast<Label *>(wc->adopt(job_label()));
        win_btn = wc->add<Button>("", [this] {
            if (!st["windows"]["wine"].s().empty()) install_proton();
            else install("win", {"wine-staging", "wine-mono", "wine-gecko", "winetricks", "lib32-vulkan-icd-loader"});
        });
        win_btn->variant = Button::Accent;
        win_row->set_control(wc);
        std::string wpre = sk::home() + "/.local/share/delay/windows";
        winfolder = row(b, tr("Windows 프로그램 폴더"), "~/.local/share/delay/windows/drive_c", "folder");
        winfolder->chevron = true;
        winfolder->clicked = [wpre] { sk::detach({"xdg-open", "file://" + wpre + "/drive_c"}); };
        wincfg = row(b, tr("Windows 호환성 설정"), tr("Windows 버전, 그래픽, 라이브러리 (winecfg)"), "configure");
        wincfg->chevron = true;
        wincfg->clicked = [wpre] {
            sk::detach({"sh", "-c", "mkdir -p \"$1\" && WINEPREFIX=\"$1\" WINEDEBUG=-all exec winecfg 2>/dev/null", "winecfg", wpre});
        };
        winmode = row(b, tr("앱별 실행 방식"), "", "view-list-details");
        winmode->chevron = true;
        winmode->clicked = [] { sk::detach({"delay-winengine", "--settings"}); };

        // ---- anti-cheat
        b->add<Spacer>(8, 0);
        eac_x = b->add<Expander>(tr("안티치트 (EAC Linux v2)"), "", "g:shield", true);
        key(eac_x->head, "eac");
        auto *nb = eac_x->body->add<Box>(Box::Column, 0);
        nb->pad[3] = 48;
        eac_next = nb->add<Label>("", 13);
        eac_next->wrap = true;
        eac_grid = eac_x->body->add<Box>(Box::Column, 10);
        eac_grid->pad[3] = 48;
        eac_act = eac_x->body->add<Box>(Box::Row, 8);
        eac_act->pad[3] = 48;
        eac_act->pad[0] = 6;
        eac_hint = eac_act->add<Label>("", 13);
        eac_hint->tone = Tone::Secondary;
        eac_hint->wrap = true;
        eac_hint->stretch = 1;
        eac_hint->valign = Align::Center;
        eac_btn = eac_act->add<Button>("", [this] { eac_action(); });
        eac_btn->variant = Button::Accent;
        eac_btn->fixed_h = 32;
        eac_btn->valign = Align::Center;

        // ---- Android
        auto *ah = b->add<SectionHeader>(tr("Android 앱"));
        key(ah, "android");
        and_row = row(b, tr("Android 앱"), "", "phone");
        auto *ac = new Box(Box::Row, 8);
        and_inst = ac->add<Button>(tr("설치"), [this] { install("and", {"waydroid"}); });
        and_inst->variant = Button::Accent;
        and_open = ac->add<Button>("", [] { sk::detach({"delay-android-apps"}); });
        and_row->set_control(ac);
        apk_row = row(b, tr(".apk 파일 설치"), tr("다운로드한 Android 앱 설치"), "g:apk");
        apk_row->set_control(new Button(tr("파일 찾아보기"), [this] { pick_apk(); }));
        auto *km = row(b, tr("키 매핑"), tr("키보드와 마우스로 Android 게임 플레이"), "input-keyboard");
        km->chevron = true;
        km->clicked = [this] { ctx->navigate("keymapping"); };

        // ---- Mac / Linux
        b->add<SectionHeader>(tr("기타"));
        auto *mac = row(b, tr("Mac 앱"), tr("Mac 앱은 그대로 실행되지 않습니다. .dmg·.pkg 파일을 두 번 클릭하면 Linux·Windows·웹 버전을 찾아 줍니다."), "g:mac");
        mac->set_control(new Button(tr("Mac에서 쓰던 앱 찾기"), [] { sk::detach({"delay-store", "--mac"}); }));
        lnx_row = row(b, tr("다른 Linux 시스템의 앱"), "", "g:terminal");
        auto *lc = new Box(Box::Row, 8);
        lnx_line = static_cast<Label *>(lc->adopt(job_label()));
        lnx_inst = lc->add<Button>(tr("설치 (한 번 클릭)"), [this] { install("lnx", {"distrobox", "podman", "fuse-overlayfs"}); });
        lnx_inst->variant = Button::Accent;
        lnx_store = lc->add<Button>(tr("Store에서 찾기"), [] { sk::detach({"delay-store", "--linux"}); });
        lnx_row->set_control(lc);
        adv_row = row(b, tr("고급"), "", "dialog-information");
        sync();
    }

    void shown() override { load(); }
    void load() {
        ctx->call("appsupport.status", Json::arr(), guard([this](const Json &r) { if (!r.has("error")) st = r; sync(); }));
        ctx->call("appsupport.eac", Json::arr(), guard([this](const Json &r) { if (r.has("items")) { eac = r; fill_eac(); } sync(); }));
    }

    void sync() {
        bool idle = job.empty();
        const Json &w = st["windows"];
        bool wine = !w["wine"].s().empty();
        win_row->set_subtitle(wine ? tr("설치됨 · ") + w["wine"].s() + (w["proton"].truthy() ? std::string(" · Proton") : tr(" · Proton 없음 (Wine으로 실행)"))
                                         + tr(". .exe와 .msi 파일을 두 번 클릭하면 실행됩니다.")
                                   : tr("Windows 프로그램(.exe, .msi)을 실행하려면 설치하세요"));
        win_line->set_visible(job == "win");
        win_line->set_text(job_line);
        win_btn->set_visible(!wine || !w["proton"].truthy());
        win_btn->set_text(wine ? tr("Proton 설치 (게임용)") : tr("설치"));
        win_btn->set_enabled(idle);
        winfolder->set_visible(wine);
        wincfg->set_visible(wine);
        winmode->set_visible(wine);
        winmode->set_subtitle(w["proton"].truthy() ? tr("프로그램마다 Proton 또는 Wine을 고릅니다") : tr("Proton이 없어 모든 프로그램이 Wine으로 실행됩니다"));

        // anti-cheat
        eac_x->head->set_subtitle(!eac["summary"].s().empty() ? eac["summary"].s()
                                  : eac["ready"].truthy() ? tr("준비됨 · 안티치트가 필요한 게임을 실행할 수 있습니다")
                                  : tr("안티치트를 쓰는 게임은 아래 요구 사항 8개가 모두 충족되어야 합니다")
                                        + (eac["mock"].truthy() ? tr(" (delay-eac 없음: 추정값)") : std::string()));
        std::string next = !eac["next_step"].s().empty() ? eac["next_step"].s() : eac["epic"].s();
        eac_next->set_visible(!next.empty());
        eac_next->set_text(next);
        std::string es = eac["state"].s();
        eac_act->set_visible(es != "unsupported" && es != "ready" && es != "ready_waiting_epic");
        eac_hint->set_text(es == "mok_pending" ? tr("다시 시작하면 파란 화면(MokManager)에서 'Enroll MOK'를 고르고 설정 때 정한 암호를 입력하세요.")
                           : es == "firmware_required" ? tr("BIOS에서 보안 부팅, TPM, IOMMU를 켜야 합니다.")
                           : es == "reboot_required" ? tr("모든 준비가 끝났습니다. 안티치트 모드로 다시 시작하세요.")
                           : tr("설정하면 안티치트 커널과 보안 부팅 키를 설치한 뒤 다시 시작합니다."));
        eac_btn->set_text(es == "mok_pending" ? tr("다시 시작") : es == "firmware_required" ? tr("BIOS 설정 열기")
                          : es == "reboot_required" ? tr("안티치트 모드로 다시 시작") : tr("안티치트 모드 설정"));
        eac_btn->set_enabled(idle);

        // Android
        const Json &a = st["android"];
        and_row->set_subtitle(!a["installed"].truthy() ? tr("Android 앱 지원이 설치되어 있지 않습니다")
                              : !a["initialized"].truthy() ? tr("DelayOS에서 Android 앱 실행: F-Droid에서 앱을 받거나 .apk 파일을 설치하세요. 앱마다 별도 창으로 열립니다")
                              : a["running"].truthy() ? tr("실행 중") : tr("설정됨"));
        and_inst->set_visible(!a["installed"].truthy());
        and_inst->set_enabled(idle);
        and_open->set_visible(a["installed"].truthy());
        and_open->set_text(a["initialized"].truthy() ? tr("열기") : tr("설정"));
        and_open->variant = a["initialized"].truthy() ? Button::Ghost : Button::Accent;
        apk_row->set_visible(a["initialized"].truthy());

        // Linux
        const Json &l = st["linux"];
        bool db = l["distrobox"].truthy();
        lnx_row->set_subtitle(db ? tr("Linux 앱 지원 설치됨 · .deb, .rpm 파일을 두 번 클릭하면 설치할 수 있습니다")
                                 : tr("Debian, Ubuntu, Fedora용 앱(.deb, .rpm)을 쓰려면 'Linux 앱 지원'을 한 번 설치하세요"));
        lnx_line->set_visible(job == "lnx");
        lnx_line->set_text(job_line);
        lnx_inst->set_visible(!db);
        lnx_inst->set_enabled(idle);
        lnx_store->set_visible(db);
        adv_row->set_visible(db);
        std::string bx;
        for (size_t i = 0; i < l["boxes"].size(); i++) bx += (i ? ", " : "") + l["boxes"][i].s();
        adv_row->set_subtitle(tr("Linux 앱 지원은 Distrobox와 Podman으로 동작합니다") + (bx.empty() ? std::string() : " · " + bx));
    }

    // the eight checks, two to a line (QML Grid columns: 2, 260 px cells, 40 apart)
    void fill_eac() {
        eac_grid->clear();
        const Json &it = eac["items"];
        Box *line = nullptr;
        for (size_t i = 0; i < it.size(); i++) {
            if (i % 2 == 0) line = eac_grid->add<Box>(Box::Row, 40);
            const Json &d = it[i];
            std::string s = !d["status"].s().empty() ? d["status"].s() : d["ok"].truthy() ? "ok" : "fail";
            std::string fix = s == "fail" ? d["fix"].s() : "";
            auto *cell = line->add<EacCell>(s, d["label"].s() + (s == "pending" ? tr(" (다시 시작 후)") : s == "not_required" ? tr(" (필요 없음)") : std::string()), fix);
            if (!d["known"].truthy()) cell->title->tone = Tone::Secondary;
        }
        // the header opens when the games cannot be played yet
        eac_x->set_open(!eac["playable"].truthy());
        ctx->window()->request_layout();
    }

    void eac_action() {
        std::string es = eac["state"].s();
        if (es == "mok_pending") sk::detach({"systemctl", "reboot"});
        else if (es == "firmware_required") sk::detach({"systemctl", "reboot", "--firmware-setup"});
        else if (es == "reboot_required") sk::detach({"pkexec", "delay-eac", "boot"});
        else spawn("eac", {"konsole", "--hide-menubar", "-e", "pkexec", "/usr/local/bin/delay-eac", "setup"});
    }

    // ---- jobs
    void spawn(const std::string &id, std::vector<std::string> argv) {
        if (!job.empty()) return;
        job = id;
        ctx->spawn("as-" + id, std::move(argv), guard([this](std::string_view l) { job_line = std::string(l); sync(); }), guard([this, id](int code) {
            job.clear();
            load();
            // installed here after 앱 지원 left it out: the Store section and the Start entries come back
            const char *kind = id == "win" ? "Windows" : id == "and" ? "Android" : id == "lnx" ? "Linux" : nullptr;
            if (code == 0 && kind) ctx->call("pkgs.support_add", Json::arr({kind}));
            if (code == 0) ctx->toast(tr("완료했습니다"), "g:check");
            else if (!Ctx::cancelled(code)) ctx->toast(tr("작업을 완료하지 못했습니다"), "g:cross");
        }));
        sync();
    }
    void install(const std::string &id, std::vector<std::string> pkgs) {
        if (!job.empty()) return;
        job_line = tr("설치를 준비하는 중…");
        std::vector<std::string> a{"pkexec", HELPER, "install"};
        a.insert(a.end(), pkgs.begin(), pkgs.end());
        spawn(id, a);
    }
    // Proton for games: proton-delayos (umu-launcher on a CPU without x86-64-v3), install medium first, then network
    void install_proton() {
        if (!job.empty()) return;
        job_line = tr("설치를 준비하는 중…");
        spawn("win", {"pkexec", HELPER, "proton-install"});
    }
    void pick_apk() {
        portal::ChooserOptions o;
        o.title = tr("Android 앱 선택");
        o.filters = {{tr("Android 앱 (*.apk *.xapk)"), {"*.apk", "*.xapk"}}};
        portal::choose_file(o, guard([](std::vector<std::string> uris) {
            if (uris.empty()) return;
            std::string p = portal::uri_to_path(uris[0]);
            if (!p.empty()) sk::detach({"delay-open", p});
        }));
    }
};

DS_SETTINGS_PAGE("appsupport", AppSupportPage);
} // namespace
} // namespace ds::settings
