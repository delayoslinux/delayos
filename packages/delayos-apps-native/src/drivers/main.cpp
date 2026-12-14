// 하는 일: '드라이버' 창(delay-drivers)의 C++ 판이에요. 찾은 장치와 권장 드라이버를 보여 주고 설치해요.
//          아래쪽 '성능 최적화'는 CPU 맞춤 패키지·커널·Proton 상태(cpuopt.status)를 읽고 바꿔요.
// 부르는 곳: /usr/bin/delay-drivers 가 /usr/lib/delayos/delay-drivers-native 를 실행해요
//          (DELAY_APPS_PY=1 이면 파이썬/QML 판 apps/drivers/qml/main.qml).
// 장치 목록은 common/drivers.cpp (syskit/drivers.py 와 같은 결과), 설치는 pkexec delay-sys-helper 그대로예요.
#include "../common/drivers.h"
#include "../common/syskit.h"
#include "../common/uikit.h"
#include "../settings/widgets.h"
#include "core/loop.h"
#include "ui/app.h"
#include "ui/controls.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "wl/wl.h"
#include <glob.h>
#include <algorithm>
#include <map>
#include <regex>
#include <string>
#include <vector>

using namespace ds;
using namespace ds::ui;
using sk::Json;
using sk::tr;

namespace {
constexpr const char *kAppId = "org.delayos.Drivers";
constexpr const char *kHelper = "/usr/lib/delayos/delay-sys-helper";
Window *g_win = nullptr;
// the Settings page `page`, brought to the front: the launch carries an xdg-activation token from this click (DR-14)
void open_settings(const std::string &page) {
    Wl::get().activation_token([page](const std::string &tok) {
        if (!tok.empty()) setenv("XDG_ACTIVATION_TOKEN", tok.c_str(), 1);
        sk::detach({"delay-settings", page});
        unsetenv("XDG_ACTIVATION_TOKEN");
    });
}
// QString::arg for the numbered placeholders of the translated texts
std::string arg(std::string s, const std::string &a) { return sk::replace_all(std::move(s), "%1", a); }
std::string arg2(std::string s, const std::string &a, const std::string &b) { return sk::replace_all(sk::replace_all(std::move(s), "%1", a), "%2", b); }
std::vector<std::string> svec(const Json &a) { std::vector<std::string> v; for (size_t i = 0; i < a.size(); i++) v.push_back(a[i].s()); return v; }

// ---------------------------------------------------------------- cpuopt.status (syskit/cpuopt.py)
std::string level_name(const std::string &l) {
    if (l == "v3") return "x86-64-v3 (AVX2)";
    if (l == "v4") return "x86-64-v4 (AVX-512)";
    if (l == "znver4") return "AMD Zen 4 (znver4)";
    if (l == "znver5") return "AMD Zen 5 (znver5)";
    if (l == "generic") return tr("기본 x86-64");
    return l;
}

Json proton_status() {
    std::map<std::string, std::string> info;
    for (auto &l : sk::lines(sk::pyout({"/usr/bin/delay-steam-compat", "--status"}, 10))) {
        auto p = l.find(':');
        std::string k = sk::strip(l.substr(0, p)), v = p == std::string::npos ? "" : sk::strip(l.substr(p + 1));
        info[k] = v;
    }
    Json avail = Json::arr();
    for (auto &x : sk::split(info["available"], ',')) {
        std::string s = sk::strip(x);
        if (!s.empty() && s != "-") avail.push(s);
    }
    std::string pref = info.count("preferred") ? info["preferred"] : "-", cur = info["steam default"];
    Json r = Json::obj();
    r.set("available", avail);
    r.set("preferred", pref == "-" ? "" : pref);
    r.set("default", sk::starts(cur, "(") ? "" : cur);
    return r;
}

Json cpuopt_status() {
    Json proton;
    sk::Res st;
    sk::parallel({[&] { proton = proton_status(); }, [&] { st = sk::sh({"/usr/local/bin/delay-cpu-opt", "status", "--json"}, 15); }});
    bool ok = false;
    Json s = Json::parse(st.out, &ok);
    if (!ok || !s.is_obj()) {
        s = Json::obj();
        s.set("cpu", ""); s.set("level", "generic"); s.set("enabled", ""); s.set("pending", false); s.set("kernel", "");
        s.set("running", ""); s.set("localKernel", false); s.set("signedBoot", false); s.set("source", ""); s.set("baseRepo", false);
    }
    std::string lv = s["level"].s(), en = s["enabled"].s();
    s.set("levelName", level_name(lv));
    s.set("enabledName", (en == "v3" || en == "v4" || en == "znver4" || en == "znver5" || en == "generic") ? level_name(en) : "");
    bool sup = lv == "v3" || lv == "v4" || lv == "znver4" || lv == "znver5";
    s.set("supported", sup);
    // proton-delayos is an x86-64-v3 build: never offered on an older CPU ("illegal instruction")
    s.set("protonPkg", s["baseRepo"].truthy() && sup && sk::sh({"pacman", "-Si", "proton-delayos"}, 10).rc == 0 ? "proton-delayos" : "");
    s.set("proton", proton);
    std::string x3d;
    glob_t g{};
    if (glob("/sys/bus/platform/drivers/amd_x3d_vcache/*/amd_x3d_mode", 0, nullptr, &g) == 0 && g.gl_pathc)
        x3d = sk::strip(sk::read_file(g.gl_pathv[0]));
    globfree(&g);
    s.set("x3dMode", x3d);
    return s;
}

// ---------------------------------------------------------------- the status card's 52 px orange tile (g:package)
class PkgTile : public Widget {
public:
    PkgTile() { fixed_w = fixed_h = 52; valign = Align::Center; }
    void paint(Canvas &c, const Rect &) override {
        // gradient #F2A043 -> #D06A1A, top to bottom: drawn in 13 bands (no gradient fill in Canvas)
        constexpr int N = 13;
        c.round(rect, theme::T::rMd, Color::rgb(0xE18530));
        for (int i = 0; i < N; i++) {
            float t = (i + .5f) / N;
            auto mix = [t](int a, int b) { return uint8_t(a + (b - a) * t); };
            Color col{mix(0xF2, 0xD0), mix(0xA0, 0x6A), mix(0x43, 0x1A), 255};
            float y0 = rect.y + rect.h * i / N, y1 = rect.y + rect.h * (i + 1) / N;
            float inset = 0;   // the bands stay inside the rounded corners
            float rr = theme::T::rMd, dy = std::min(y0 - rect.y, rect.y + rect.h - y1);
            if (dy < rr) inset = rr - std::sqrt(std::max(0.f, rr * rr - (rr - dy) * (rr - dy)));
            c.fill({rect.x + inset, y0, rect.w - 2 * inset, y1 - y0 + .5f}, col);
        }
        settings::draw_tinted(c, "g:package", rect.x + 13, rect.y + 13, 26, Color::rgb(0xFFF1D1));
    }
};

// "최신" with an 8 px green dot
class UpToDate : public Widget {
public:
    UpToDate() { valign = Align::Center; }
    Size measure(float) override { const auto &l = lay_.get(tr("최신"), 12, Weight::Normal, 1); return {14 + l.width(), 20}; }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = theme::get();
        c.round({rect.x, rect.y + rect.h / 2 - 4, 8, 8}, 4, t.success());
        const auto &l = lay_.get(tr("최신"), 12, Weight::Normal, c.scale());
        c.text(l, rect.x + 14, rect.y + (rect.h - l.height()) / 2 + l.ascent(), t.success());
    }
private:
    struct { TextLayout l; const TextLayout &get(const std::string &s, float sz, Weight w, float sc) { if (!l.same(s, sz, w, sc, 0)) l.set(s, sz, w, sc, 0); return l; } } lay_;
};

class Root : public Box {
public:
    Root() : Box(Column, 4) {
        pad[0] = 24; pad[1] = 32; pad[2] = 24; pad[3] = 32;
        add<Label>(tr("드라이버"), 28, Weight::SemiBold);
        add<Spacer>(8, 0);
        // ---- status card
        auto *card = add<settings::CardBox>(Row, 16);
        card->padding(18);
        card->fixed_h = 92;
        card->adopt(new PkgTile());
        auto *col = card->add<Box>(Column, 3);
        col->stretch = 1;
        col->valign = Align::Center;
        st_title_ = col->add<Label>(tr("장치를 확인하는 중…"), 17, Weight::SemiBold);
        st_sub_ = col->add<Label>(tr("그래픽, Wi-Fi, 오디오 장치를 확인하고 게임에 맞는 드라이버를 권장합니다."), 12);
        st_sub_->tone = Tone::Secondary;
        st_sub_->max_lines = 1;
        bar_ = col->add<ProgressBar>();
        bar_->set_visible(false);
        all_btn_ = card->add<Button>(tr("모두 설치"), [this] { install_all(); });
        all_btn_->variant = Button::Accent;
        all_btn_->fixed_h = 32;
        all_btn_->valign = Align::Center;
        re_btn_ = card->add<Button>(tr("다시 확인"), [this] { load(); });
        re_btn_->glyph = "refresh";   // QML: theme icon view-refresh
        re_btn_->fixed_h = 32;
        re_btn_->valign = Align::Center;
        add<Spacer>(4, 0);
        // ---- devices
        add<SectionHeader>(tr("감지된 장치"));
        spin_ = add<settings::Spinner>(24);
        devs_box_ = add<Box>(Column, 4);
        // ---- 성능 최적화 (shown once cpuopt.status answered)
        opt_head_ = add<SectionHeader>(tr("성능 최적화"));
        opt_pkg_ = add<SettingsRow>(tr("CPU 맞춤 패키지"), "", "package");
        opt_pkg_->set_card(true);
        opt_pkg_->set_subtitle_lines(2);
        opt_kernel_ = add<SettingsRow>(tr("CPU 맞춤 커널"), "", "terminal");
        opt_kernel_->set_card(true);
        opt_kernel_->set_subtitle_lines(2);
        opt_proton_ = add<SettingsRow>(tr("Proton (Windows 게임 호환 도구)"), "", "gamepad");
        opt_proton_->set_card(true);
        opt_proton_->set_subtitle_lines(2);
        {
            auto *b = new Box(Row, 8);
            pkg_on_ = b->add<Button>(tr("켜기"), [this] { ask_enable(); });
            pkg_on_->variant = Button::Accent;
            pkg_on_->fixed_w = 72;
            pkg_off_ = b->add<Button>(tr("끄기"), [this] { ask_disable(); });
            pkg_off_->fixed_w = 72;
            opt_pkg_->set_control(b);
        }
        {
            auto *b = new Box(Row, 8);
            k_inst_ = b->add<Button>(tr("설치"), [this] { run_opt("kernel-install"); });
            k_inst_->fixed_w = 72;
            k_rm_ = b->add<Button>(tr("제거"), [this] { run_opt("kernel-remove"); });
            k_rm_->fixed_w = 72;
            opt_kernel_->set_control(b);
        }
        {
            auto *b = new Box(Row, 8);
            p_inst_ = b->add<Button>(tr("설치"), [this] { run_opt("proton"); });
            p_inst_->variant = Button::Accent;
            p_inst_->fixed_w = 72;
            p_up_ = b->add<Button>("ProtonUp-Qt", [] { sk::detach({"protonup-qt"}); });
            opt_proton_->set_control(b);
        }
        for (Widget *w : std::initializer_list<Widget *>{opt_head_, opt_pkg_, opt_kernel_, opt_proton_}) w->set_visible(false);
        // ---- 관련 설정
        add<SectionHeader>(tr("관련 설정"));
        auto *r1 = add<SettingsRow>(tr("업데이트 및 드라이버"), tr("시스템 업데이트 확인"));
        r1->set_card(true);
        r1->set_subtitle_lines(2);
        r1->tile_icon = "view-refresh";
        r1->chevron = true;
        r1->clicked = [] { open_settings("update"); };
        auto *r2 = add<SettingsRow>(tr("디스플레이"), tr("해상도, 새로 고침 빈도, VRR"), "monitor");
        r2->set_card(true);
        r2->set_subtitle_lines(2);
        r2->chevron = true;
        r2->clicked = [] { open_settings("display"); };
        refresh_status();
    }

    void load() {
        loading_ = true;
        refresh_status();
        sk::work::run([this] { scan_ = sk::drivers::detect(); }, [this] {
            loading_ = false;
            if (scan_.is_arr()) devs_ = scan_;
            fill_devs();
            refresh_status();
        });
    }
    void load_opt() {
        sk::work::run([this] { opt_scan_ = cpuopt_status(); }, [this] {
            if (opt_scan_.is_obj() && !opt_scan_.has("error")) { opt_ = opt_scan_; have_opt_ = true; }
            refresh_opt();
        });
    }

private:
    Json devs_ = Json::arr(), scan_, opt_ = Json::obj(), opt_scan_;
    bool loading_ = true, have_opt_ = false;
    std::string job_, line_, opt_job_, opt_line_;   // job_: slot or "__all__"; opt_job_: enable|disable|kernel-install|kernel-remove|proton
    float frac_ = 0;
    std::vector<std::string> all_rest_;
    Label *st_title_, *st_sub_;
    ProgressBar *bar_;
    Button *all_btn_, *re_btn_, *pkg_on_, *pkg_off_, *k_inst_, *k_rm_, *p_inst_, *p_up_;
    settings::Spinner *spin_;
    Box *devs_box_;
    SectionHeader *opt_head_;
    SettingsRow *opt_pkg_, *opt_kernel_, *opt_proton_;
    std::map<std::string, std::pair<SettingsRow *, Button *>> rows_;   // slot -> row, its 설치 button

    int missing_count() const {
        int n = 0;
        for (size_t i = 0; i < devs_.size(); i++) n += !devs_[i]["ok"].truthy();
        return n;
    }
    void refresh_status() {
        int miss = missing_count();
        st_title_->set_text(loading_ ? tr("장치를 확인하는 중…") : !job_.empty() ? tr("드라이버 설치 중")
                            : miss ? arg(tr("권장 드라이버 %1개를 설치할 수 있습니다"), std::to_string(miss)) : tr("모든 드라이버가 최신입니다"));
        st_sub_->set_text(!job_.empty() ? line_ : tr("그래픽, Wi-Fi, 오디오 장치를 확인하고 게임에 맞는 드라이버를 권장합니다."));
        bar_->set_visible(!job_.empty());
        bar_->indeterminate = frac_ <= 0;
        bar_->set_value(frac_);
        all_btn_->set_visible(miss > 0 && job_.empty());
        re_btn_->set_visible(miss == 0 && job_.empty());
        re_btn_->set_enabled(!loading_);
        spin_->set_visible(loading_ && devs_.size() == 0);
        for (auto &[slot, rb] : rows_)
            if (rb.second) rb.second->set_enabled(job_.empty());
        refresh_opt();
    }
    static std::string glyph_for(const std::string &kind, bool &theme_icon) {
        theme_icon = false;
        if (kind == tr("그래픽")) return "monitor";
        if (kind == "Wi-Fi") { theme_icon = true; return "network-wireless"; }
        if (kind == tr("이더넷")) { theme_icon = true; return "network-wired"; }
        if (kind == tr("오디오")) return "speaker";
        if (kind == tr("게임")) return "gamepad";
        return "package";
    }
    void fill_devs() {
        devs_box_->clear();
        rows_.clear();
        for (size_t i = 0; i < devs_.size(); i++) {
            const Json &d = devs_[i];
            bool ok = d["ok"].truthy(), ti = false;
            std::string g = glyph_for(d["kind"].s(), ti);
            std::string sub = tr("현재 드라이버: ") + d["driver"].s() + tr("\n권장: ") + d["recommended"].s();
            if (!ok) sub += "  (" + sk::join(svec(d["missing"]), ", ") + ")";
            auto *r = devs_box_->add<SettingsRow>(d["kind"].s() + " · " + d["name"].s(), sub, ti ? std::string() : g);
            r->set_card(true);
            r->set_subtitle_lines(2);
            if (ti) r->tile_icon = g;
            Button *btn = nullptr;
            if (ok) {
                r->set_control(new UpToDate());
            } else {
                Json dd = d;
                btn = new Button(tr("설치"), [this, dd] { install(dd["slot"].s(), svec(dd["missing"]), dd["action"].s()); });
                btn->variant = Button::Accent;
                btn->fixed_w = 72;
                btn->set_enabled(job_.empty());
                r->set_control(btn);
            }
            rows_[d["slot"].s()] = {r, btn};
        }
    }
    void install(const std::string &slot, const std::vector<std::string> &pkgs, const std::string &action) {
        job_ = slot;
        line_ = tr("설치를 준비하는 중…");
        frac_ = 0;
        std::vector<std::string> a{"pkexec", kHelper};
        if (action == "gpu-setup") a.push_back("gpu-setup");
        else { a.push_back("install"); a.insert(a.end(), pkgs.begin(), pkgs.end()); }
        refresh_status();
        sk::work::spawn(a, [this](std::string_view l) {
            line_ = std::string(l);
            // pacman '( 3/12) installing …': downloads are the first half, installing the second
            static const std::regex re(R"(^\(\s*(\d+)/(\d+)\)\s+(installing|upgrading))");
            std::smatch m;
            if (std::regex_search(line_, m, re)) frac_ = .5f + .5f * std::stof(m[1]) / std::max(1.f, std::stof(m[2]));
            else if (line_.find("downloading") != std::string::npos) frac_ = std::min(.5f, frac_ + .02f);
            refresh_status();
        }, [this](int code) { install_done(code); });
    }
    // 12-10: rows that need delay-gpu-setup (NVIDIA) go through it first, the rest after it
    void install_all() {
        std::vector<std::string> p;
        bool gpu = false;
        for (size_t i = 0; i < devs_.size(); i++) {
            const Json &d = devs_[i];
            if (d["ok"].truthy()) continue;
            if (d["action"].s() == "gpu-setup") gpu = true;
            else for (auto &x : svec(d["missing"])) p.push_back(x);
        }
        if (gpu) { all_rest_ = p; install("__all__", {}, "gpu-setup"); }
        else if (!p.empty()) { all_rest_.clear(); install("__all__", p, ""); }
    }
    void install_done(int code) {
        if (code == 0 && job_ == "__all__" && !all_rest_.empty()) { auto rest = all_rest_; all_rest_.clear(); install("__all__", rest, ""); return; }
        job_.clear();
        all_rest_.clear();
        frac_ = 0;
        load();
        if (code == 126 || code == 127) return;   // pkexec: password prompt cancelled
        g_win->toast(code == 0 ? tr("드라이버를 설치했습니다. 다시 시작하면 적용됩니다.") : tr("드라이버를 설치하지 못했습니다"), code == 0 ? "check" : "cross");
    }

    // ---- 성능 최적화
    void refresh_opt() {
        for (Widget *w : std::initializer_list<Widget *>{opt_head_, opt_pkg_, opt_proton_}) w->set_visible(have_opt_);
        if (!have_opt_) { opt_kernel_->set_visible(false); return; }
        const Json &o = opt_;
        bool sup = o["supported"].truthy(), en = !o["enabled"].s().empty() && o["enabled"].truthy();
        bool idle = opt_job_.empty() && job_.empty();
        std::string kern = o["kernel"].s();
        // 패키지
        opt_pkg_->set_subtitle(opt_job_ == "enable" || opt_job_ == "disable" ? opt_line_
            : o["cpu"].s() + "\n" + (!sup ? tr("이 CPU는 기본 패키지를 사용합니다 (x86-64-v3 미지원)")
              : en ? arg2(tr("사용 중: %1 최적화 빌드 (%2 저장소)"), o["enabledName"].s(), "DelayOS")
              : o["pending"].truthy() ? tr("네트워크에 연결되면 자동으로 적용됩니다: ") + o["levelName"].s()
              : tr("사용 가능: ") + o["levelName"].s() + tr(" · 그래픽·데스크톱 핵심 패키지를 이 CPU용 DelayOS 빌드로 바꿉니다")));
        pkg_on_->set_visible(sup && !en);
        pkg_off_->set_visible(en);
        pkg_on_->set_enabled(idle);
        pkg_off_->set_enabled(idle);
        // 커널
        opt_kernel_->set_visible(sup && (en || o["localKernel"].truthy() || !kern.empty()));
        opt_kernel_->set_subtitle(sk::starts(opt_job_, "kernel") ? opt_line_
            : o["signedBoot"].truthy() ? tr("Secure Boot용 서명 커널(linux-delayos)을 사용 중이라 설치할 수 없습니다")
            : !kern.empty() ? tr("설치됨: ") + kern + tr(" · 실행 중: ") + o["running"].s() + tr("\nlinux-delayos는 부팅 메뉴의 고급 옵션에 남아 있습니다")
            : tr("이 CPU 수준으로 빌드한 커널을 추가합니다. 기본 커널(linux-delayos)은 부팅 메뉴에 그대로 남습니다"));
        k_inst_->set_visible(kern.empty() && !o["signedBoot"].truthy());
        k_rm_->set_visible(!kern.empty());
        k_inst_->set_enabled(idle);
        k_rm_->set_enabled(idle);
        // Proton
        const Json &pr = o["proton"];
        std::string ppkg = o["protonPkg"].s(), pref = pr["preferred"].s(), def = pr["default"].s();
        opt_proton_->set_subtitle(opt_job_ == "proton" ? opt_line_
            : !pref.empty() ? tr("Steam Play 기본 도구: ") + (!def.empty() ? def : pref + tr(" (다음 로그인부터)"))
            : !ppkg.empty() ? arg(tr("%1를 설치하면 Steam Play 기본 도구로 지정됩니다"), "Proton DelayOS")
            : tr("ProtonUp-Qt로 GE-Proton을 설치할 수 있습니다"));
        auto av = svec(pr["available"]);
        p_inst_->set_visible(!ppkg.empty() && std::find(av.begin(), av.end(), ppkg) == av.end());
        p_inst_->set_enabled(idle);
        p_up_->set_visible(ppkg.empty() && pref.empty());
    }
    void ask_enable() {
        auto *d = Dialog::open(g_win, tr("CPU 맞춤 패키지를 켤까요?"),
                               arg(tr("이 PC의 CPU(%1)에 맞게 DelayOS가 다시 빌드한 패키지 저장소를 추가하고, 그래픽·데스크톱 핵심 패키지(Mesa, Qt, KWin 등)를 그 빌드로 바꿉니다. 수백 MB를 내려받습니다.\n\n언제든지 [끄기]로 Arch 기본 패키지로 되돌릴 수 있습니다."), opt_["levelName"].s()),
                               {tr("켜기"), tr("취소")}, [this](int i) { if (i == 0) run_opt("enable"); }, 0, 1);
        d->width = 460;
    }
    void ask_disable() {
        auto *d = Dialog::open(g_win, tr("기본 패키지로 되돌릴까요?"), tr("CPU 맞춤 저장소를 제거하고 그 패키지를 Arch 기본 빌드로 다시 설치합니다."),
                               {tr("되돌리기"), tr("취소")}, [this](int i) { if (i == 0) run_opt("disable"); }, 0, 1);
        d->width = 460;
    }
    void run_opt(const std::string &what) {
        opt_job_ = what;
        opt_line_ = tr("준비하는 중…");
        std::vector<std::string> a{"pkexec", kHelper};
        if (what == "proton") { a.push_back("install"); std::string p = opt_["protonPkg"].s(); a.push_back(p.empty() ? "proton-delayos" : p); }
        else { a.push_back("cpu-opt"); a.push_back(what); }
        refresh_status();
        sk::work::spawn(a, [this](std::string_view l) { opt_line_ = std::string(l); refresh_opt(); }, [this](int code) {
            std::string what = opt_job_;
            opt_job_.clear();
            if (code == 126 || code == 127) { load_opt(); refresh_status(); return; }   // pkexec: password prompt cancelled
            if (code == 0 && (what == "proton" || what == "enable")) sk::detach({"/usr/bin/delay-steam-compat"});
            load_opt();
            load();
            std::string msg;
            if (code == 0) {
                if (what == "enable") msg = tr("CPU 최적화 패키지로 바꿨습니다. 다시 시작하면 적용됩니다.");
                else if (what == "disable") msg = tr("기본 패키지로 되돌렸습니다. 다시 시작하세요.");
                else if (what == "kernel-install") msg = tr("최적화 커널을 설치했습니다. 다시 시작하면 사용됩니다.");
                else if (what == "kernel-remove") msg = tr("기본 커널로 되돌렸습니다.");
                else msg = tr("Proton을 설치했습니다. Steam을 다시 시작하면 기본 호환 도구로 쓰입니다.");
            } else if (code == 3 && what == "enable") {   // delay-cpu-opt: no DelayOS repository for this CPU level yet
                msg = tr("이 CPU용 DelayOS 최적화 저장소가 아직 없습니다. 기본 패키지를 그대로 사용합니다.");
            } else {
                msg = tr("작업을 완료하지 못했습니다");
            }
            g_win->toast(msg, code == 0 ? "check" : "cross");
        });
    }
};
} // namespace

int main(int argc, char **argv) {
    if (sk::instance::forward(kAppId, {})) return 0;
    if (!app::init(argc, argv, nullptr)) return 1;
    // 860 x min(620, available height - 40), min 640 x 420
    // kept inside a small screen too (150 % on 1280x800 = 853x533 logical)
    int h = 620, w = 860, avail_h = 800 - 48 - 40, avail_w = 1280 - 40;
    for (auto *o : Wl::get().outputs)
        if (o->lh > 0) { avail_h = o->lh - 48 - 40; avail_w = o->lw - 40; break; }
    h = std::min(620, avail_h);
    w = std::min(w, avail_w);
    h = std::max(std::min(420, avail_h), h);
    auto *win = new Window(tr("드라이버"), kAppId, w, h);
    g_win = win;
    win->set_min_size(std::min(640, avail_w), std::min(420, avail_h));
    auto *root = new Root();
    auto *sc = new Scroll();
    sc->set_content(root);
    win->set_root(sc);
    sk::instance::listen(kAppId, [](std::vector<std::string>, std::string) {});
    win->show();
    // the device and package scans read and run a lot (cold cache: 0.15 s before the first frame): after it
    Surface::after_first_frame([root] { root->load(); root->load_opt(); });
    int rc = app::run();
    sk::instance::release();
    return rc;
}
