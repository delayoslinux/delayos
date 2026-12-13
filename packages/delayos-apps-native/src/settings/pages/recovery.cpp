// 하는 일: 설정 › 시스템 › 복구 페이지예요. PC 초기화, 복구 환경으로 다시 시작, 펌웨어 설정, 복구 파티션, 시스템 스냅샷
//          (만들기 · 되돌리기 · 삭제 · 켜기).
// 부르는 곳: app.cpp 가 registry id "recovery" 로 만들어요. 뒷단: sb/recovery.cpp (읽기), 바꾸기는 pkexec delay-sys-helper.
// Port of qml/pages/Recovery.qml. Each change has its own helper command so the password prompt names it.
#include "../s5util.h"
#include "../widgets.h"
#include "ui/theme.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace s5;

constexpr const char *HELPER = "/usr/lib/delayos/delay-sys-helper";

// the first n characters (code points) of a UTF-8 string
std::string utf8_prefix(const std::string &s, size_t n) {
    size_t i = 0, c = 0;
    while (i < s.size() && c < n) { i++; while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) i++; c++; }
    return s.substr(0, i);
}

// a box painted in an accent tint (the "booted from a snapshot" notice) or the card look
class TintBox : public Box {
public:
    bool tint = true;
    explicit TintBox(Dir d, float sp) : Box(d, sp) {}
    void paint(Canvas &c, const Rect &dirty) override {
        const auto &t = theme::get();
        if (tint) c.round(rect, theme::T::rSm, t.accent.with_alpha(t.dark ? .18f : .10f));
        else {
            c.round(rect, theme::T::rMd, t.card());
            c.border(rect, theme::T::rMd, 1, t.dark ? Color::white(0.035f) : Color::rgb(0xE9E9EC));
        }
        Box::paint(c, dirty);
    }
};

// one choice of the reset dialog (내 파일 유지 / 모두 제거): picked = accent tint and rim
class ResetChoice : public Box {
public:
    bool picked = false;
    std::function<void()> clicked;
    ResetChoice(const std::string &t, const std::string &s) : Box(Column, 2) {
        padding(10, 12);
        add<Label>(t, 13, Weight::SemiBold);
        auto *l = add<Label>(s, 12);
        l->wrap = true;
        l->tone = Tone::Secondary;
    }
    bool focusable() const override { return true; }
    uint32_t cursor_shape() const override { return 9; }
    bool on_press(float, float, int b) override { return b == 0x110; }
    void on_click(float, float, int b) override { if (b == 0x110 && clicked) clicked(); }
    bool on_key(const KeyEvent &e) override {
        if (e.pressed && (e.sym == XKB_KEY_Return || e.sym == XKB_KEY_space || e.sym == XKB_KEY_KP_Enter)) { if (clicked) clicked(); return true; }
        return false;
    }
    void paint(Canvas &c, const Rect &dirty) override {
        const auto &t = theme::get();
        c.round(rect, theme::T::rSm, picked ? t.accent.with_alpha(.16f) : t.card());
        if (picked) c.border(rect, theme::T::rSm, 1.5f, t.accent);
        if (focus_visible()) c.border(rect.inset(-3), theme::T::rSm + 3, 2, t.accent);
        Box::paint(c, dirty);
    }
};

static FormField placeholder_field(const std::string &p) { FormField f; f.placeholder = p; return f; }

class RecoveryPage : public Page {
public:
    Json st = Json::obj({{"ok", false}, {"snapshots", Json::arr()}});
    bool loading = true;
    std::string job, job_line;
    long long target_num = -1;

    TintBox *booted = nullptr, *pending = nullptr;
    Label *booted_title = nullptr;
    Button *booted_btn = nullptr;
    SettingsRow *reset_row = nullptr, *adv_row = nullptr, *fw_row = nullptr, *part_row = nullptr;
    Button *reset_btn = nullptr, *adv_btn = nullptr, *fw_btn = nullptr, *part_btn = nullptr, *create_btn = nullptr;
    Label *part_ok = nullptr;
    Spinner *spin = nullptr;
    SettingsRow *unsup_row = nullptr, *off_row = nullptr, *none_row = nullptr;
    Button *on_btn = nullptr;
    Box *snap_box = nullptr;

    void build(Box *b) override {
        // ---- notices
        booted = b->add<TintBox>(Box::Row, 12);
        booted->padding(14, 16);
        booted->pad[2] = 14;
        auto *bc = booted->add<Box>(Box::Column, 2);
        bc->stretch = 1;
        bc->valign = Align::Center;
        booted_title = bc->add<Label>("", 13, Weight::SemiBold);
        auto *bs = bc->add<Label>(tr("지금 바꾸는 시스템 설정은 다시 시작하면 사라집니다. 이 상태가 잘 동작하면 계속 쓰도록 되돌릴 수 있습니다."), 13);
        bs->wrap = true;
        bs->tone = Tone::Secondary;
        booted_btn = booted->add<Button>(tr("이 상태로 되돌리기"), [this] {
            ask_rollback(st["bootedSnapshot"].i(), tr("지금 부팅한 상태"), "");
        });
        booted_btn->variant = Button::Accent;
        booted_btn->valign = Align::Center;
        pending = b->add<TintBox>(Box::Row, 12);
        pending->tint = false;
        pending->padding(12, 16);
        auto *pl = pending->add<Label>(tr("되돌리기가 준비되었습니다. 다시 시작하면 적용됩니다."), 13);
        pl->stretch = 1;
        pl->valign = Align::Center;
        auto *rb = pending->add<Button>(tr("지금 다시 시작"), [] { sk::detach({"systemctl", "reboot"}); });
        rb->variant = Button::Accent;

        // ---- recovery options
        b->add<SectionHeader>(tr("복구 옵션"));
        reset_row = row(b, tr("이 PC 초기화"), "", "view-refresh");
        key(reset_row, "reset");
        reset_btn = new Button(tr("PC 초기화"), [this] { ask_reset("keep"); });
        reset_row->set_control(reset_btn);
        adv_row = row(b, tr("고급 시작 옵션"), "", "system-reboot");
        key(adv_row, "advanced");
        adv_btn = new Button(tr("지금 다시 시작"), [this] {
            confirm(tr("복구 환경으로 다시 시작할까요?"), tr("PC가 지금 다시 시작되어 'DelayOS 복구' 메뉴가 열립니다. 저장하지 않은 작업은 먼저 저장하세요."),
                    tr("다시 시작"), [this] { run("reboot", {"reboot", "menu"}); });
        });
        adv_row->set_control(adv_btn);
        fw_row = row(b, tr("펌웨어 설정(UEFI)"), tr("메인보드 설정 화면으로 다시 시작합니다"), "g:power");
        fw_btn = new Button(tr("다시 시작"), [this] {
            confirm(tr("펌웨어 설정으로 다시 시작할까요?"), tr("PC가 지금 다시 시작되어 메인보드(UEFI) 설정 화면이 열립니다. 저장하지 않은 작업은 먼저 저장하세요."),
                    tr("다시 시작"), [this] { run("firmware", {"firmware"}); });
        });
        fw_row->set_control(fw_btn);
        part_row = row(b, tr("복구 파티션"), "", "drive-harddisk");
        key(part_row, "partition");
        auto *pc = new Box(Box::Row, 8);
        part_ok = pc->add<Label>(tr("사용 가능"), 12);
        part_ok->color = theme::get().success();
        part_ok->valign = Align::Center;
        part_btn = pc->add<Button>("", [this] { run("install-re", {"install-re"}); });
        part_row->set_control(pc);

        // ---- snapshots
        auto *hd = b->add<Box>(Box::Row, 8);
        hd->pad[0] = 28 - 12;
        auto *sh = hd->add<SectionHeader>(tr("시스템 스냅샷"));
        sh->stretch = 1;
        key(sh, "snapshots");
        create_btn = hd->add<Button>(tr("스냅샷 만들기"), [this] { ask_create(); });
        create_btn->valign = Align::Center;
        auto *ex = sub_text(b, tr("앱을 설치하거나 업데이트하기 직전과 하루에 한 번, 시스템의 상태가 자동으로 저장됩니다. 문제가 생기면 그 시점으로 되돌릴 수 있습니다. 홈 폴더의 개인 파일은 스냅샷에 들어가지 않으며 되돌려도 바뀌지 않습니다. PC를 켤 때 Esc 키를 누르면 나오는 메뉴의 '이전 상태로 부팅'에서도 고를 수 있습니다."));
        (void)ex;
        b->add<Spacer>(6, 0);
        spin = b->add<Spinner>(22);
        unsup_row = row(b, tr("이 설치에서는 스냅샷을 쓸 수 없습니다"), tr("시스템이 btrfs 파일 시스템(@ 하위 볼륨)에 설치되어 있어야 합니다"), "dialog-information");
        off_row = row(b, tr("스냅샷이 꺼져 있습니다"), "", "g:shield");
        on_btn = new Button(tr("켜기"), [this] { run("enable", {"enable"}); });
        on_btn->variant = Button::Accent;
        off_row->set_control(on_btn);
        none_row = row(b, tr("아직 스냅샷이 없습니다"), tr("다음 업데이트 전이나 내일 자동으로 만들어집니다"), "dialog-information");
        snap_box = b->add<Box>(Box::Column, 4);
        sync();
    }

    void shown() override { load(); }
    void load() {
        ctx->call("recovery.status", Json::arr(), guard([this](const Json &r) {
            loading = false;
            if (!r.has("error")) st = r;
            sync();
            fill_snaps();
        }));
    }

    void sync() {
        bool idle = job.empty();
        long long bs = st["bootedSnapshot"].i();
        booted->set_visible(bs > 0);
        booted_title->set_text(tr("이전 상태(스냅샷 ") + std::to_string(bs) + tr(")로 임시 부팅했습니다"));
        booted_btn->set_enabled(idle);
        pending->set_visible(st["pendingReboot"].truthy());

        std::string fd = sk::split(st["factoryDate"].s(), ' ').empty() ? "" : sk::split(st["factoryDate"].s(), ' ')[0];
        reset_row->set_subtitle(loading ? tr("확인하는 중…") : !st["ok"].truthy() ? tr("복구 상태를 읽지 못했습니다")
                                : !st["supported"].truthy() ? tr("이 설치(btrfs가 아님)에서는 사용할 수 없습니다. 설치 USB로 다시 설치하세요.")
                                : st["factory"].truthy() ? tr("설치 직후(") + fd + tr(") 상태로 되돌립니다. 내 파일을 유지하거나 모두 제거할 수 있습니다.")
                                : tr("초기화용 사본이 없습니다. 설치 USB로 다시 설치해야 합니다."));
        reset_btn->set_enabled(st["factory"].truthy() && st["reReady"].truthy() && idle);
        adv_row->set_subtitle(st["reReady"].truthy() ? tr("복구 환경(DelayOS 복구)으로 다시 시작합니다: 시동 복구, 이전 상태로 되돌리기, 명령 프롬프트, 펌웨어 설정")
                                                     : tr("복구 파티션이 없어 사용할 수 없습니다. PC를 켤 때 Esc 키를 누르면 부팅 메뉴가 나옵니다."));
        adv_btn->set_enabled(st["reReady"].truthy() && idle);
        fw_row->set_visible(st["uefi"].truthy());
        fw_btn->set_enabled(idle);

        const std::string &ver = st["reVersion"].s(), &img = st["reImage"].s();
        bool present = st["rePresent"].truthy(), entry = st["reEntry"].truthy();
        auto vw = sk::split(ver, ' ');
        part_row->set_subtitle(loading ? tr("확인하는 중…")
                               : job == "install-re" ? (job_line.empty() ? tr("복구 환경을 설치하는 중…") : job_line)
                               : present ? tr("정상 · ") + st["reSize"].s() + (!ver.empty() ? tr(" · 복구 환경 ") + (vw.empty() ? ver : vw[0]) : std::string())
                                             + (entry ? std::string() : tr(" · 부팅 메뉴 항목 없음"))
                               : !img.empty() ? tr("없음 · 디스크에 2 GB의 빈 공간이 있으면 만들 수 있습니다 (64 GB 이상 디스크)")
                               : tr("없음 · 이 DelayOS에는 복구 환경 이미지가 들어 있지 않습니다"));
        bool outdated = !img.empty() && !ver.empty() && img != ver;
        part_ok->set_visible(present && entry && !outdated);
        part_btn->set_visible(!loading && !img.empty() && (!present || !entry || (!ver.empty() && img != ver)));
        part_btn->set_text(!present ? tr("만들기") : !entry ? tr("복구") : tr("업데이트"));
        part_btn->set_enabled(idle);

        create_btn->set_visible(st["enabled"].truthy());
        create_btn->set_enabled(idle);
        spin->set_visible(loading);
        unsup_row->set_visible(!loading && st["ok"].truthy() && !st["supported"].truthy());
        off_row->set_visible(!loading && st["supported"].truthy() && !st["enabled"].truthy());
        off_row->set_subtitle(job == "enable" ? (job_line.empty() ? tr("켜는 중…") : job_line) : tr("켜면 업데이트 전과 하루에 한 번 자동으로 저장합니다"));
        on_btn->set_enabled(idle);
        none_row->set_visible(!loading && st["enabled"].truthy() && st["snapshots"].size() == 0);
    }

    void fill_snaps() {
        snap_box->clear();
        if (!st["enabled"].truthy()) return;
        const Json &ss = st["snapshots"];
        bool idle = job.empty();
        for (size_t i = 0; i < ss.size(); i++) {
            const Json &s = ss[i];
            std::string kind = s["kind"].s();
            std::string icon = kind == "timeline" ? "view-refresh" : sk::starts(kind, "pacman") ? "g:package" : "g:check";
            std::string num = s["num"].is_num() ? std::to_string(s["num"].i()) : s["num"].s();
            auto *r = row(snap_box, s["desc"].s() + (s["booted"].truthy() ? tr("  (지금 부팅됨)") : std::string()),
                          s["date"].s() + "  ·  " + s["kindText"].s() + "  ·  #" + num, icon);
            auto *bx = new Box(Box::Row, 8);
            long long n = s["num"].i();
            std::string desc = s["desc"].s(), date = s["date"].s();
            auto *rb = bx->add<Button>(tr("되돌리기"), [this, n, desc, date] { ask_rollback(n, desc, date); });
            rb->set_enabled(idle && !st["pendingReboot"].truthy());
            auto *db = bx->add<Button>(tr("삭제"), [this, n, desc, date] {
                confirm(tr("스냅샷을 삭제할까요?"), "'" + desc + "' (" + date + tr(") 스냅샷을 삭제합니다. 이 시점으로는 더 이상 되돌릴 수 없습니다."), tr("삭제"),
                        [this, n] { target_num = n; run("delete", {"snapshot-delete", std::to_string(n)}); });
            });
            db->set_enabled(idle && !s["booted"].truthy());
            r->set_control(bx);
        }
        ctx->window()->request_layout();
    }

    // ---- jobs: the page's short names -> delay-sys-helper commands
    static std::vector<std::string> helper_args(std::vector<std::string> a) {
        if (a[0] == "reboot") {
            std::string m = a.size() > 1 ? a[1] : "";
            if (sk::starts(m, "reset-")) return {"recovery-reset", m};
            return {"recovery-reboot", m.empty() ? "menu" : m};
        }
        if (a[0] == "enable") a[0] = "snapshots-enable";
        else if (a[0] == "firmware") a[0] = "firmware-setup";
        else if (a[0] == "install-re") a[0] = "recovery-install";
        return a;
    }
    void run(const std::string &id, std::vector<std::string> args) {
        if (!job.empty()) return;
        job = id;
        job_line.clear();
        std::vector<std::string> a{"pkexec", HELPER};
        for (auto &x : helper_args(std::move(args))) a.push_back(x);
        ctx->spawn("rec-" + id, a, guard([this](std::string_view l) { job_line = std::string(l); sync(); }), guard([this](int code) { done(code); }));
        sync();
        fill_snaps();
    }
    void done(int code) {
        std::string j = job;
        job.clear();
        load();
        if (j == "reboot" || j == "firmware") {
            if (code != 0 && !Ctx::cancelled(code)) ctx->toast(tr("다시 시작하지 못했습니다"), "g:cross");
            return;
        }
        std::string ok = j == "create" ? tr("스냅샷을 만들었습니다") : j == "delete" ? tr("스냅샷을 삭제했습니다")
                         : j == "rollback" ? tr("되돌렸습니다. 다시 시작하면 적용됩니다.") : j == "enable" ? tr("스냅샷 기능을 켰습니다")
                         : j == "install-re" ? tr("복구 환경을 설치했습니다") : tr("완료했습니다");
        if (code == 0) ctx->toast(ok);
        else if (!Ctx::cancelled(code)) ctx->toast(tr("작업을 완료하지 못했습니다"), "g:cross");
    }

    // ---- dialogs
    void confirm(const std::string &title, const std::string &text, const std::string &ok, std::function<void()> yes, float width = 0) {
        auto *d = Dialog::open(ctx->window(), title, text, {ok, tr("취소")}, guard([yes](int i) { if (i == 0) yes(); }), 0, 1);
        if (width > 0) d->width = width;
    }
    void ask_rollback(long long n, const std::string &desc, const std::string &date) {
        confirm(tr("이 시점으로 되돌릴까요?"),
                "'" + desc + "'" + (date.empty() ? std::string() : " (" + date + ")")
                    + tr(" 상태로 시스템을 되돌립니다.\n\n· 그 뒤에 설치한 앱, 드라이버, 시스템 설정이 그때로 돌아갑니다.\n· 홈 폴더의 개인 파일은 그대로 둡니다.\n· 지금 상태도 스냅샷으로 남으므로 다시 돌아올 수 있습니다.\n· 다시 시작해야 적용됩니다."),
                tr("되돌리기"), [this, n] { target_num = n; run("rollback", {"snapshot-rollback", std::to_string(n)}); }, 440);
    }
    void ask_create() {
        form_dialog(ctx->window(), tr("스냅샷 만들기"), tr("지금 시스템 상태를 저장합니다. 알아보기 쉬운 이름을 붙여 두세요."), tr("만들기"),
                    {placeholder_field(tr("예: 드라이버 바꾸기 전"))}, bguard(this, [this](const std::vector<std::string> &v) {
                        std::string d = sk::strip(v[0]);
                        run("create", {"snapshot-create", utf8_prefix(d.empty() ? tr("수동 스냅샷") : d, 60)});
                        return true;
                    }));
    }
    void ask_reset(const std::string &mode) {
        auto m = std::make_shared<std::string>(mode);
        auto *col = new Box(Box::Column, 8);
        auto *k = col->add<ResetChoice>(tr("내 파일 유지"), tr("앱과 설정은 제거하고 홈 폴더의 개인 파일, 계정, Wi-Fi 설정은 유지합니다."));
        auto *w = col->add<ResetChoice>(tr("모두 제거"), tr("개인 파일, 계정, 앱, 설정을 전부 삭제합니다. 되돌릴 수 없습니다."));
        k->picked = *m == "keep";
        w->picked = *m == "wipe";
        k->clicked = [m, k, w] { *m = "keep"; k->picked = true; w->picked = false; k->update(); w->update(); };
        w->clicked = [m, k, w] { *m = "wipe"; k->picked = false; w->picked = true; k->update(); w->update(); };
        auto *d = Dialog::open(ctx->window(), tr("이 PC 초기화"),
                               tr("PC가 복구 환경으로 다시 시작되고, 거기에서 한 번 더 확인한 뒤 초기화합니다. 저장하지 않은 작업은 먼저 저장하세요."),
                               {tr("다시 시작"), tr("취소")}, guard([this, m](int i) { if (i == 0) run("reboot", {"reboot", "reset-" + *m}); }), 0, 1, col);
        d->width = 460;
    }
};

DS_SETTINGS_PAGE("recovery", RecoveryPage);
} // namespace
} // namespace ds::settings
