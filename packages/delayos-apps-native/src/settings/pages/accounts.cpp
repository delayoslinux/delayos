// 하는 일: 설정 › 계정 페이지예요. 내 이름과 사진을 바꾸고, 로그인 옵션·다른 사용자·온라인 계정으로 보내 줘요.
// 부르는 곳: app.cpp 가 registry id "accounts" 로 만들어요. 뒷단: sb/accounts.cpp (accounts.me, set_realname, set_avatar). Port of Accounts.qml.
#include "../s6ui.h"
#include "ui/portal.h"

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace ds::settings::s6;

// 84 px round picture, or the first letter of the name on a grey disc
class Avatar : public Widget {
public:
    std::string path, letter;
    Avatar() { fixed_w = fixed_h = 84; valign = Align::Center; }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = theme::get();
        c.round(rect, 42, t.dark ? Color::rgb(0x3A3A3F) : Color::rgb(0xDADDE3));
        if (!path.empty()) {
            draw_icon(c, path, rect);
            // round the corners off with the window colour: one strip per row of the quarter circle
            Color bg = t.windowBg();
            float r = rect.w / 2;
            for (int row = 0; row < int(r); row++) {
                float dy = r - (float(row) + 0.5f);
                float ext = r - std::sqrt(std::max(0.f, r * r - dy * dy));
                if (ext <= 0.f) continue;
                c.round({rect.x - 0.5f, rect.y + row, ext + 0.5f, 1}, 0, bg);
                c.round({rect.x + rect.w - ext, rect.y + row, ext + 0.5f, 1}, 0, bg);
                c.round({rect.x - 0.5f, rect.y + rect.h - row - 1, ext + 0.5f, 1}, 0, bg);
                c.round({rect.x + rect.w - ext, rect.y + rect.h - row - 1, ext + 0.5f, 1}, 0, bg);
            }
        } else {
            Text tx;
            tx.str = letter;
            tx.size = 34;
            tx.weight = Weight::SemiBold;
            const TextLayout &l = tx.at(c.scale());
            c.text(l, rect.x + (rect.w - l.width()) / 2, rect.y + (rect.h - l.height()) / 2 + l.ascent(), t.text2());
        }
    }
};

class AccountsPage : public Page {
public:
    Json me;
    Avatar *av;
    Label *name, *sub;
    SettingsRow *r_name, *r_users;
    bool busy = false;

    void build(Box *b) override {
        auto *head = b->add<Box>(Box::Row, 18);
        head->pad[2] = 14;
        av = head->add<Avatar>();
        auto *col = head->add<Box>(Box::Column, 3);
        col->valign = Align::Center;
        name = col->add<Label>("", 20, Weight::SemiBold);
        sub = col->add<Label>("", 13);
        sub->tone = Tone::Secondary;
        b->add<SectionHeader>(tr("사용자 정보"));
        r_name = mkrow(b, tr("이름"), "", "user");
        r_name->set_control(new Button(tr("바꾸기"), [this] { rename(); }));
        auto *rp = mkrow(b, tr("사진"), tr("로그인 화면과 시작 메뉴에 표시됩니다"), "camera-photo");
        rp->set_control(new Button(tr("파일 찾아보기"), [this] { pick(); }));
        b->add<SectionHeader>(tr("계정 설정"));
        auto *lo = mkrow(b, tr("로그인 옵션"), tr("암호 변경, 자동 로그인, 화면 잠금"), "lock");
        lo->chevron = true; lo->clicked = [this] { ctx->navigate("loginopts"); };
        r_users = mkrow(b, tr("다른 사용자"), tr("이 PC를 쓰는 다른 사람 추가"), "system-users");
        r_users->chevron = true; r_users->clicked = [this] { ctx->navigate("users"); };
        auto *on = mkrow(b, tr("온라인 계정"), tr("Google, Nextcloud 등"), "user-identity");
        on->chevron = true; on->clicked = [] { sk::detach({"kcmshell6", "kcm_kaccounts"}); };
    }
    void shown() override { reload(); }
    void reload() {
        ctx->call("accounts.me", Json::arr(), guard([this](const Json &r) {
            if (r.has("error") || !r.is_obj()) return;
            me = r;
            ctx->me_changed();
            std::string n = me["name"].str();
            name->set_text(n);
            sub->set_text(me["user"].truthy() ? me["user"].str() + " · " + me["kind"].str() : "");
            r_name->set_subtitle(n);
            av->path = me["avatar"].str();
            av->letter = n.empty() ? "?" : n.substr(0, u8first(n));
            for (auto &ch : av->letter) if (ch >= 'a' && ch <= 'z') ch = ch - 'a' + 'A';
            av->update();
            std::vector<std::string> o;
            for (size_t k = 0; k < me["others"].size(); k++) o.push_back(me["others"][k].str());
            r_users->set_subtitle(o.empty() ? tr("이 PC를 쓰는 다른 사람 추가") : sk::join(o, ", "));
        }));
    }
    void rename() {
        auto *f = new TextField("", {});
        f->fixed_h = 34;
        f->set_text(me["name"].str());
        f->select_all();
        auto acc = std::make_shared<Dialog *>(nullptr);
        auto val = std::make_shared<std::string>(me["name"].str());
        f->changed = [val](const std::string &t) { *val = t; };
        f->submitted = [acc] { if (*acc) (*acc)->finish(0); };
        *acc = Dialog::open(ctx->window(), tr("이름 바꾸기"), "", {tr("저장"), tr("취소")}, guard([this, acc, val](int i) {
            *acc = nullptr;
            std::string n = sk::strip(*val);
            if (i != 0 || n.empty() || busy) return;
            busy = true;
            ctx->call("accounts.set_realname", Json::arr({n}), guard([this](const Json &r) {
                busy = false;
                reload();
                if (r.has("error") || (r["ok"].type() == Json::Bool && !r["ok"].b())) ctx->toast(tr("이름을 바꾸지 못했습니다"), "g:cross");
            }));
        }), 0, 1, f);
        ctx->window()->set_focus(f, true);
    }
    void pick() {
        portal::ChooserOptions o;
        o.title = tr("사진 선택");
        o.current_folder = sk::home();
        o.filters = {{tr("이미지"), {"*.png", "*.jpg", "*.jpeg", "*.webp", "*.bmp", "*.gif", "*.svg"}}, {tr("모든 파일 (*)"), {"*"}}};
        portal::choose_file(o, guard([this](std::vector<std::string> uris) {
            if (uris.empty()) return;
            std::string p = portal::uri_to_path(uris[0]);
            if (p.empty()) return;
            ctx->call("accounts.set_avatar", Json::arr({p}), guard([this](const Json &r) {
                reload();
                // (the picture is converted to a 256 px PNG first: a file that cannot be read, or a huge one, is refused)
                if (r["ok"].b()) ctx->toast(tr("사진을 바꿨습니다"));
                else ctx->toast(r["msg"].str() == "too large" ? tr("사진 파일이 너무 큽니다")
                                : r["msg"].str() == "unreadable" ? tr("이 사진 형식은 읽을 수 없습니다") : tr("사진을 바꾸지 못했습니다"), "g:cross");
            }));
        }));
    }
};
} // namespace
DS_SETTINGS_PAGE("accounts", AccountsPage);
} // namespace ds::settings
