// 하는 일: 설정 › 계정 › 로그인 옵션 페이지예요. 계정 암호 만들기·바꾸기, 자동 로그인, 화면 잠금(시간, 절전 복귀, 유예 시간)을 바꿔요.
// 부르는 곳: app.cpp 가 registry id "loginopts" 로 만들어요. 뒷단: sb/loginopts.cpp. Port of LoginOptions.qml.
#include "../s6ui.h"
#include <cstring>

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace ds::settings::s6;

const long kMinutes[] = {1, 2, 3, 5, 10, 15, 30, 60};
const long kGraces[] = {0, 5, 10, 30, 60, 300};

std::string mlabel(long m) { return m >= 60 && m % 60 == 0 ? fmt1(tr("%1시간"), std::to_string(m / 60)) : fmt1(tr("%1분"), std::to_string(m)); }
std::string glabel(long s) { return s == 0 ? tr("바로 암호 묻기") : s < 60 ? fmt1(tr("%1초"), std::to_string(s)) : fmt1(tr("%1분"), std::to_string(s / 60)); }

class LoginOptsPage : public Page {
public:
    Json st;
    SettingsRow *r_pw, *r_auto, *r_lock, *r_timeout, *r_resume, *r_grace;
    Button *pwbtn;
    Toggle *autotg, *locktg, *resumetg;
    PickDropdown *timedd, *gracedd;
    std::vector<long> mvals, gvals;
    bool loading = false;
    // password dialog state (kept here so a refused attempt can reopen the dialog with the message)
    std::string cur_, new_, again_, error_;

    void build(Box *b) override {
        b->add<SectionHeader>(tr("암호"));
        r_pw = key(mkrow(b, tr("암호"), "", "lock"), "lo-password");
        pwbtn = new Button(tr("변경"), [this] { open_pw(); });
        r_pw->set_control(pwbtn);

        b->add<SectionHeader>(tr("자동 로그인"));
        r_auto = key(mkrow(b, tr("자동 로그인"), "", "user"), "lo-autologin");
        autotg = tog_row(r_auto, false, guard([this](bool on) { apply("loginopts.set_autologin", Json::arr({on}), tr("자동 로그인을 바꾸지 못했습니다")); }));

        b->add<SectionHeader>(tr("화면 잠금"));
        r_lock = key(mkrow(b, tr("자리를 비우면 화면 잠그기"), "", "system-lock-screen"), "lo-autolock");
        locktg = tog_row(r_lock, true, guard([this](bool on) { lockset("autolock", Json(on)); }));
        r_timeout = key(mkrow(b, tr("화면을 잠그기 전까지 기다릴 시간"), "", "chronometer"), "lo-timeout");
        timedd = dd_row(r_timeout, {}, 0, guard([this](int i) { if (i >= 0 && i < int(mvals.size())) lockset("timeout", Json(mvals[size_t(i)])); }), 163);
        r_resume = key(mkrow(b, tr("절전 모드에서 깨어나면 암호 묻기"), "", "g:moon"), "lo-resume");
        resumetg = tog_row(r_resume, true, guard([this](bool on) { lockset("resume", Json(on)); }));
        r_grace = key(mkrow(b, tr("잠긴 직후 암호 없이 풀 수 있는 시간"), tr("이 시간 안에는 마우스나 키보드만 움직여도 잠금이 풀립니다"), "lock"), "lo-grace");
        gracedd = dd_row(r_grace, {}, 0, guard([this](int i) { if (i >= 0 && i < int(gvals.size())) lockset("grace", Json(gvals[size_t(i)])); }), 163);
    }
    void shown() override { load(); }
    void lockset(const char *k, Json v) {
        if (loading) return;
        apply("loginopts.set_lock", Json::arr({k, std::move(v)}), tr("화면 잠금을 바꾸지 못했습니다"));
    }
    static std::vector<long> with_cur(const long *b, const long *e, long cur) {
        std::vector<long> l(b, e);
        if (std::find(l.begin(), l.end(), cur) == l.end()) { l.push_back(cur); std::sort(l.begin(), l.end()); }
        return l;
    }
    void load() {
        ctx->call("loginopts.state", Json::arr(), guard([this](const Json &r) { if (!r.has("error") && r.is_obj()) { st = r; fill(); } }));
    }
    void fill() {
        loading = true;
        bool nopass = st["noPass"].truthy();
        r_pw->set_subtitle(nopass ? tr("이 계정에는 암호가 없습니다. 암호를 만들면 로그인할 때와 잠금 화면에서 묻습니다") : tr("계정 암호를 바꿉니다"));
        pwbtn->set_text(nopass ? tr("추가") : tr("변경"));
        r_auto->set_subtitle(st["live"].truthy() ? tr("라이브 세션에서는 바꿀 수 없습니다")
                             : st["autoNoPass"].truthy() ? tr("암호가 없는 계정이라 자동으로 로그인합니다. 암호를 만들면 다음 시작부터 꺼집니다")
                             : st["autoOther"].truthy() ? fmt1(tr("지금은 %1 계정이 자동으로 로그인합니다"), st["autoOther"].str())
                                                        : tr("PC를 켜면 로그인 화면 없이 이 계정으로 바로 로그인합니다"));
        autotg->set_enabled(!st["live"].truthy() && !st["autoNoPass"].truthy());
        autotg->set_checked(st["autologin"].truthy(), false);
        bool al = !(st["autolock"].type() == Json::Bool && !st["autolock"].b());
        r_lock->set_subtitle(nopass ? tr("암호가 없는 계정은 잠금 화면에서 Enter 키만 누르면 풀립니다") : tr("PC를 사용하지 않은 채로 정한 시간이 지나면 화면을 잠급니다"));
        locktg->set_checked(al, false);
        r_timeout->set_enabled(al);
        long to = st["timeout"].truthy() ? long(st["timeout"].i()) : 5;
        mvals = with_cur(std::begin(kMinutes), std::end(kMinutes), to);
        std::vector<std::string> mn;
        for (long m : mvals) mn.push_back(mlabel(m));
        dd_set(timedd, mn, int(std::find(mvals.begin(), mvals.end(), to) - mvals.begin()) % int(mvals.size()));
        resumetg->set_checked(!(st["resume"].type() == Json::Bool && !st["resume"].b()), false);
        long gr = st.has("grace") ? long(st["grace"].i()) : 5;
        gvals = with_cur(std::begin(kGraces), std::end(kGraces), gr);
        std::vector<std::string> gn;
        for (long g : gvals) gn.push_back(glabel(g));
        dd_set(gracedd, gn, int(std::find(gvals.begin(), gvals.end(), gr) - gvals.begin()) % int(gvals.size()));
        loading = false;
    }
    void apply(const char *fn, Json args, const std::string &fail) {
        ctx->call(fn, std::move(args), guard([this, fail](const Json &r) {
            if (!r.has("error") && r["ok"].type() == Json::Bool && r["ok"].b()) { load(); return; }
            load();   // the controls go back to what is stored
            if (!r["cancelled"].truthy()) ctx->toast(fail, "g:cross");
        }));
    }

    // ---- password dialog (the buttons close a dialog, so a refused password opens it again with the message)
    void open_pw() { cur_.clear(); new_.clear(); again_.clear(); error_.clear(); pw_dialog(); }
    void pw_dialog() {
        bool nopass = st["noPass"].truthy();
        auto *box = new Box(Box::Column, 8);
        box->fixed_w = 320;
        auto dlg = std::make_shared<Dialog *>(nullptr);
        auto field = [&](const std::string &ph, std::string *store) {
            auto *f = box->add<TextField>(ph);
            f->password = true;
            f->fixed_h = 34;
            f->set_text(*store);
            f->changed = [store](const std::string &t) { *store = t; };
            return f;
        };
        TextField *fc = nullptr;
        if (!nopass) fc = field(tr("현재 암호"), &cur_);
        TextField *fn = field(tr("새 암호"), &new_);
        TextField *fa = field(tr("새 암호 확인"), &again_);
        if (fc) fc->submitted = [this, fn] { ctx->window()->set_focus(fn, true); };
        fn->submitted = [this, fa] { ctx->window()->set_focus(fa, true); };
        fa->submitted = [dlg] { if (*dlg) (*dlg)->finish(0); };
        if (!error_.empty()) {
            auto *e = box->add<Label>(error_, 13);
            e->color = theme::get().dangerText();
            e->wrap = true;
        }
        *dlg = Dialog::open(ctx->window(), nopass ? tr("암호 만들기") : tr("암호 변경"), "", {tr("저장"), tr("취소")},
                            guard([this, dlg](int i) {
                                *dlg = nullptr;
                                if (i == 0) save_pw(); else wipe();
                            }), 0, 1, box);
        ctx->window()->set_focus(nopass ? fn : fc, true);
    }
    void wipe() {
        for (std::string *s : {&cur_, &new_, &again_}) { explicit_bzero(s->data(), s->size()); s->clear(); }
        error_.clear();
    }
    void save_pw() {
        if (new_.empty()) { error_ = tr("새 암호를 입력하세요"); pw_dialog(); return; }
        if (new_ != again_) { error_ = tr("새 암호가 서로 다릅니다"); pw_dialog(); return; }
        error_.clear();
        ctx->call("loginopts.change_password", Json::arr({cur_, new_}), guard([this](const Json &r) {
            if (!r.has("error") && r["ok"].type() == Json::Bool && r["ok"].b()) {
                wipe();
                load();
                ctx->toast(tr("암호를 바꿨습니다"), "g:check");
                return;
            }
            std::string m = r["msg"].str();
            error_ = m == "wrong" ? tr("현재 암호가 올바르지 않습니다")
                   : m == "short" ? tr("새 암호가 너무 짧습니다")
                   : m == "same" ? tr("새 암호가 이전 암호와 너무 비슷합니다")
                   : m == "weak" ? tr("더 복잡한 암호를 사용하세요")
                   : m == "wait" ? tr("암호를 바꾼 지 얼마 되지 않았습니다. 나중에 다시 시도하세요")
                   : tr("암호를 바꾸지 못했습니다");
            if (m == "wrong") cur_.clear();
            pw_dialog();
        }));
    }
};
} // namespace
DS_SETTINGS_PAGE("loginopts", LoginOptsPage);
} // namespace ds::settings
