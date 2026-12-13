// 하는 일: 설정 › 계정 › 다른 사용자 페이지예요. 내 계정 유형, 계정 추가, 사용자마다 유형·이름·암호 재설정·삭제를 해요.
// 부르는 곳: app.cpp 가 registry id "users" 로 만들어요. 뒷단: sb/users.cpp (pkexec 도우미 그대로). Port of Users.qml.
#include "../s6ui.h"
#include <cstring>

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace ds::settings::s6;

bool valid_login(const std::string &s) {
    if (s.empty() || s.size() > 31) return false;
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i];
        bool lower = c >= 'a' && c <= 'z';
        if (i == 0 ? !(lower || c == '_') : !(lower || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    }
    return true;
}

class UsersPage : public Page {
public:
    Json st;
    std::string openUser, error;
    Json target;                 // the account a dialog works on
    bool addAdmin = false, addNoPass = false, delFiles = false;
    std::string f_real, f_login, f_pw, f_pw2, f_name, f_new, f_new2;
    Box *meBox = nullptr, *usersBox = nullptr;
    SettingsRow *r_add;
    PickDropdown *meDd = nullptr;
    bool locked() const { return st["live"].truthy(); }

    void build(Box *b) override {
        b->add<SectionHeader>(tr("내 계정"));
        meBox = b->add<Box>(Box::Column, 4);
        b->add<SectionHeader>(tr("다른 사용자"));
        r_add = key(mkrow(b, tr("계정 추가"), tr("가족이나 이 PC를 함께 쓰는 사람의 계정을 만듭니다"), "list-add"), "us-add");
        r_add->set_control(new Button(tr("계정 추가"), [this] { open_add(); }));
        usersBox = b->add<Box>(Box::Column, 4);
    }
    void shown() override { load(); }
    void load() {
        ctx->call("users.state", Json::arr(), guard([this](const Json &r) { if (!r.has("error") && r.is_obj()) { st = r; fill(); } }));
    }
    std::string kind_text(const Json &u) const { return u["admin"].truthy() ? tr("관리자") : tr("표준 사용자"); }
    std::string sub_text(const Json &u) const {
        std::vector<std::string> l{u["user"].str(), kind_text(u)};
        std::string pw = u["pw"].str(), se = u["session"].str();
        if (pw == "none") l.push_back(tr("암호 없음")); else if (pw == "locked") l.push_back(tr("로그인 잠김"));
        if (se == "active") l.push_back(tr("로그인됨")); else if (se == "closing") l.push_back(tr("로그아웃하는 중"));
        return sk::join(l, " · ");
    }
    std::string fail_text(const Json &r, const std::string &general) const {
        std::string m = r["msg"].str(), n = target["user"].str();
        if (m == "lastadmin") return tr("이 PC에는 관리자가 한 명 이상 있어야 합니다");
        if (m == "busy") return fmt1(tr("%1 계정이 로그인되어 있거나 프로그램이 실행 중입니다. 그 계정에서 로그아웃하거나 PC를 다시 시작한 뒤 시도하세요"), n);
        if (m == "self") return tr("지금 로그인한 계정에는 할 수 없습니다");
        if (m == "live") return tr("라이브 세션에서는 계정을 바꿀 수 없습니다");
        if (m == "taken") return tr("이미 사용 중인 로그인 이름입니다");
        if (m == "home") return tr("같은 이름의 홈 폴더가 이미 있습니다. 다른 로그인 이름을 사용하세요");
        if (m == "name") return tr("로그인 이름은 영문 소문자로 시작하고 영문 소문자, 숫자, -, _만 쓸 수 있습니다 (31자까지)");
        if (m == "realname") return tr("이름에 쓸 수 없는 문자가 있거나 너무 깁니다 ( : , = 는 쓸 수 없습니다)");
        if (m == "password") return tr("이 암호는 사용할 수 없습니다");
        if (m == "unsupported") return tr("이 계정에서는 할 수 없는 작업입니다");
        return general;
    }
    static bool okr(const Json &r) { return !r.has("error") && r["ok"].type() == Json::Bool && r["ok"].b(); }

    void fill() {
        const Json &me = st["me"];
        long admins = long(st["admins"].i());
        meBox->clear();
        bool sole = me["admin"].truthy() && admins <= 1;
        auto *row = key(mkrow(meBox, me["name"].str(),
                              locked() ? tr("라이브 세션에서는 계정을 바꿀 수 없습니다")
                              : sole ? fmt1(tr("%1 · 이 PC의 하나뿐인 관리자라서 표준 사용자로 바꿀 수 없습니다"), me["user"].str())
                                     : me["user"].str(),
                              me["avatar"].truthy() ? me["avatar"].str() : "user"), "us-me");
        meDd = dd_row(row, {tr("표준 사용자"), tr("관리자")}, me["admin"].truthy() ? 1 : 0, nullptr, 163);
        meDd->set_enabled(!locked() && !me["unlisted"].truthy() && !sole);
        meDd->changed = guard([this, me](int i) {
            if (i == (me["admin"].truthy() ? 1 : 0)) return;
            target = me;
            if (i == 0) self_dialog(); else set_type(meDd, me, true);
        });
        usersBox->clear();
        for (size_t k = 0; k < st["users"].size(); k++) user_rows(st["users"][k], admins);
    }
    void user_rows(const Json &u, long admins) {
        bool shown_ = openUser == u["user"].str(), soleAdmin = u["admin"].truthy() && admins <= 1;
        auto *col = usersBox->add<Box>(Box::Column, 4);
        auto *row = mkrow(col, u["name"].truthy() ? u["name"].str() : u["user"].str(), sub_text(u), u["avatar"].truthy() ? u["avatar"].str() : "user");
        row->expandable = true;
        row->expanded = shown_;
        std::string login = u["user"].str();
        row->clicked = [this, login] { openUser = openUser == login ? "" : login; fill(); };
        if (!shown_) return;
        auto *sub = col->add<Box>(Box::Column, 4);
        sub->pad[3] = 24;
        auto *rt = mkrow(sub, tr("계정 유형"), soleAdmin ? tr("이 PC의 하나뿐인 관리자입니다") : tr("관리자는 앱 설치와 시스템 설정 변경을 할 수 있습니다"));
        auto *dd = dd_row(rt, {tr("표준 사용자"), tr("관리자")}, u["admin"].truthy() ? 1 : 0, nullptr, 163);
        dd->set_enabled(!locked() && !soleAdmin);
        Json uu = u;
        dd->changed = guard([this, dd, uu](int i) { if (i != (uu["admin"].truthy() ? 1 : 0)) set_type(dd, uu, i == 1); });
        auto *rn = mkrow(sub, tr("이름"), u["name"].str());
        rn->set_enabled(!locked());
        rn->set_control(new Button(tr("바꾸기"), [this, uu] { open_name(uu); }));
        auto *rp = mkrow(sub, tr("암호"), u["pw"].str() == "none" ? tr("이 계정에는 암호가 없습니다") : tr("암호를 잊었을 때 새 암호를 정해 줍니다"));
        rp->set_enabled(!locked());
        rp->set_control(new Button(u["pw"].str() == "none" ? tr("암호 만들기") : tr("암호 재설정"), [this, uu] { open_pw(uu); }));
        auto *rd = mkrow(sub, tr("계정 삭제"),
                         u["session"].truthy() ? tr("로그인되어 있는 계정은 삭제할 수 없습니다. 먼저 그 계정에서 로그아웃하세요")
                         : soleAdmin ? tr("하나뿐인 관리자 계정은 삭제할 수 없습니다") : tr("이 PC에서 계정을 지웁니다"));
        rd->set_enabled(!locked() && !u["session"].truthy() && !soleAdmin);
        auto *del = new Button(tr("삭제"), [this, uu] { open_delete(uu); });
        del->variant = Button::Danger;
        rd->set_control(del);
    }
    // account type from a dropdown: a refused change puts the dropdown back
    void set_type(PickDropdown *dd, const Json &u, bool admin) {
        target = u;
        ctx->call("users.set_admin", Json::arr({u["user"].str(), admin}), guard([this](const Json &r) {
            if (okr(r)) { load(); return; }
            if (!r["cancelled"].truthy()) ctx->toast(fail_text(r, tr("계정 유형을 바꾸지 못했습니다")), "g:cross");
            load();
        }));
        (void)dd;
    }
    void self_dialog() {
        Dialog::open(ctx->window(), tr("내 계정을 표준 사용자로 바꿀까요?"),
                     tr("앱 설치나 시스템 설정 변경을 할 때마다 다른 관리자의 암호가 필요해집니다. 다시 관리자가 되려면 다른 관리자가 바꿔 줘야 합니다."),
                     {tr("바꾸기"), tr("취소")}, guard([this](int i) { if (i == 0) set_type(meDd, st["me"], false); else load(); }), 0, 1);
    }

    // ---- dialogs. A button closes a dialog, so a refused entry opens it again with the message
    void wipe() {
        for (std::string *s : {&f_pw, &f_pw2, &f_new, &f_new2}) { explicit_bzero(s->data(), s->size()); s->clear(); }
        f_real.clear(); f_login.clear(); f_name.clear(); error.clear();
    }
    void open_add() { wipe(); addAdmin = false; addNoPass = false; add_dialog(); }
    void add_dialog() {
        auto *box = new Box(Box::Column, 8);
        box->fixed_w = 380;
        auto dlg = std::make_shared<Dialog *>(nullptr);
        auto *fr = form_field(box, tr("이름 (예: 홍길동)"), &f_real);
        auto *fl = form_field(box, tr("로그인 이름 (영문 소문자와 숫자, 예: gildong)"), &f_login);
        TextField *p1 = nullptr, *p2 = nullptr;
        if (!addNoPass) { p1 = form_field(box, tr("암호"), &f_pw, true); p2 = form_field(box, tr("암호 확인"), &f_pw2, true); }
        fr->submitted = [this, fl] { ctx->window()->set_focus(fl, true); };
        fl->submitted = [this, p1, dlg] { if (p1) ctx->window()->set_focus(p1, true); else if (*dlg) (*dlg)->finish(0); };
        if (p1) p1->submitted = [this, p2] { ctx->window()->set_focus(p2, true); };
        if (p2) p2->submitted = [dlg] { if (*dlg) (*dlg)->finish(0); };
        form_toggle(box, tr("암호 없이 만들기"), tr("로그인할 때 암호를 묻지 않습니다. 암호는 나중에 만들 수 있습니다"), addNoPass,
                    [this](bool on) { addNoPass = on; if (on) { f_pw.clear(); f_pw2.clear(); } });
        form_toggle(box, tr("관리자"), tr("앱 설치와 시스템 설정 변경을 할 수 있습니다"), addAdmin, [this](bool on) { addAdmin = on; });
        form_error(box, error);
        *dlg = Dialog::open(ctx->window(), tr("계정 추가"), tr("로그인 이름은 나중에 바꿀 수 없습니다."), {tr("추가"), tr("취소")},
                            guard([this, dlg](int i) { *dlg = nullptr; if (i == 0) save_add(); else wipe(); }), 0, 1, box);
        ctx->window()->set_focus(fr, true);
    }
    void save_add() {
        std::string login = sk::strip(f_login), real = sk::strip(f_real);
        if (!valid_login(login)) { error = fail_text(Json::obj({{"msg", "name"}}), ""); add_dialog(); return; }
        if (!addNoPass) {
            if (f_pw.empty()) { error = tr("암호를 입력하세요"); add_dialog(); return; }
            if (f_pw != f_pw2) { error = tr("암호가 서로 다릅니다"); add_dialog(); return; }
        }
        error.clear();
        ctx->call("users.add_user", Json::arr({login, real, addAdmin, addNoPass ? std::string() : f_pw, addNoPass}), guard([this, login](const Json &r) {
            if (okr(r)) { wipe(); openUser = login; load(); ctx->toast(fmt1(tr("%1 계정을 추가했습니다"), login), "g:check"); return; }
            if (r["cancelled"].truthy()) return;
            error = fail_text(r, tr("계정을 추가하지 못했습니다"));
            add_dialog();
        }));
    }
    void open_name(const Json &u) {
        wipe();
        target = u;
        f_name = u["name"].str();
        name_dialog();
    }
    void name_dialog() {
        auto *box = new Box(Box::Column, 8);
        box->fixed_w = 340;
        auto dlg = std::make_shared<Dialog *>(nullptr);
        auto *f = form_field(box, tr("이름"), &f_name);
        f->submitted = [dlg] { if (*dlg) (*dlg)->finish(0); };
        form_error(box, error);
        *dlg = Dialog::open(ctx->window(), tr("이름 바꾸기"), fmt1(tr("%1 계정의 이름입니다. 로그인 화면에 표시됩니다."), target["user"].str()),
                            {tr("저장"), tr("취소")}, guard([this, dlg](int i) { *dlg = nullptr; if (i == 0) save_name(); else wipe(); }), 0, 1, box);
        ctx->window()->set_focus(f, true);
    }
    void save_name() {
        std::string n = sk::strip(f_name);
        if (n.empty()) { error = tr("이름을 입력하세요"); name_dialog(); return; }
        error.clear();
        ctx->call("users.set_realname", Json::arr({target["user"].str(), n}), guard([this](const Json &r) {
            if (okr(r)) { wipe(); load(); return; }
            if (r["cancelled"].truthy()) return;
            error = fail_text(r, tr("이름을 바꾸지 못했습니다"));
            name_dialog();
        }));
    }
    void open_pw(const Json &u) { wipe(); target = u; pw_dialog(); }
    void pw_dialog() {
        auto *box = new Box(Box::Column, 8);
        box->fixed_w = 380;
        auto dlg = std::make_shared<Dialog *>(nullptr);
        auto *n1 = form_field(box, tr("새 암호"), &f_new, true);
        auto *n2 = form_field(box, tr("새 암호 확인"), &f_new2, true);
        n1->submitted = [this, n2] { ctx->window()->set_focus(n2, true); };
        n2->submitted = [dlg] { if (*dlg) (*dlg)->finish(0); };
        form_error(box, error);
        std::string who = target["name"].truthy() ? target["name"].str() : target["user"].str();
        *dlg = Dialog::open(ctx->window(), target["pw"].str() == "none" ? tr("암호 만들기") : tr("암호 재설정"),
                            fmt1(tr("%1 님의 새 암호를 정합니다. 이전 암호로 잠가 둔 저장된 암호(KDE 지갑)는 새 암호로 열리지 않을 수 있습니다."), who),
                            {tr("저장"), tr("취소")}, guard([this, dlg](int i) { *dlg = nullptr; if (i == 0) save_pw(); else wipe(); }), 0, 1, box);
        ctx->window()->set_focus(n1, true);
    }
    void save_pw() {
        if (f_new.empty()) { error = tr("새 암호를 입력하세요"); pw_dialog(); return; }
        if (f_new != f_new2) { error = tr("새 암호가 서로 다릅니다"); pw_dialog(); return; }
        error.clear();
        std::string who = target["name"].truthy() ? target["name"].str() : target["user"].str();
        ctx->call("users.set_password", Json::arr({target["user"].str(), f_new}), guard([this, who](const Json &r) {
            if (okr(r)) { wipe(); load(); ctx->toast(fmt1(tr("%1 님의 암호를 바꿨습니다"), who), "g:check"); return; }
            if (r["cancelled"].truthy()) return;
            error = fail_text(r, tr("암호를 바꾸지 못했습니다"));
            pw_dialog();
        }));
    }
    void open_delete(const Json &u) { wipe(); target = u; delFiles = false; delete_dialog(); }
    void delete_dialog() {
        bool std_home = target["homeStd"].truthy();
        auto *box = new Box(Box::Column, 8);
        box->fixed_w = 400;
        auto *t = form_toggle(box, tr("홈 폴더와 파일도 삭제"), std_home ? tr("끄면 파일을 그대로 둡니다") : tr("이 계정의 홈 폴더는 여기서 지울 수 없습니다"),
                              delFiles && std_home, [this](bool on) { delFiles = on; });
        t->set_enabled(std_home);
        form_error(box, error);
        std::string user = target["user"].str(), home = target["home"].str();
        Dialog::open(ctx->window(), fmt1(tr("%1 계정을 삭제할까요?"), target["name"].truthy() ? target["name"].str() : user),
                     fmt2(tr("%1 계정만 삭제합니다. 홈 폴더(%2)의 파일은 지우지 않고 그대로 두며, 삭제한 뒤에는 관리자만 열 수 있습니다."), user, home) +
                         (std_home ? "\n" + fmt2(tr("%1 계정과 홈 폴더(%2)의 모든 파일을 삭제합니다. 문서, 사진, 앱 설정이 모두 사라지며 되돌릴 수 없습니다."), user, home) : ""),
                     {tr("삭제"), tr("취소")}, guard([this](int i) { if (i == 0) do_delete(); else wipe(); }), 0, 1, box);
    }
    void do_delete() {
        std::string who = target["name"].truthy() ? target["name"].str() : target["user"].str(), home = target["home"].str();
        ctx->call("users.delete_user", Json::arr({target["user"].str(), delFiles && target["homeStd"].truthy()}), guard([this, who, home](const Json &r) {
            if (okr(r)) {
                openUser.clear();
                load();
                if (r["warn"].str() == "homeleft") ctx->toast(fmt1(tr("계정은 삭제했지만 홈 폴더(%1)는 지우지 못했습니다"), home), "g:cross");
                else ctx->toast(fmt1(tr("%1 계정을 삭제했습니다"), who), "g:check");
                return;
            }
            if (r["cancelled"].truthy()) { load(); return; }
            error = fail_text(r, tr("계정을 삭제하지 못했습니다"));
            load();
            delete_dialog();
        }));
    }
};
} // namespace
DS_SETTINGS_PAGE("users", UsersPage);
} // namespace ds::settings
