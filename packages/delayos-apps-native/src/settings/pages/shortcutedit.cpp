// 하는 일: 설정 › 키보드 단축키 › 단축키 바꾸기 페이지예요. 동작마다 키를 보고, 새 키를 눌러 바꾸고, 기본값으로 되돌리고, 명령 단축키를 더하거나 빼요.
// 부르는 곳: app.cpp 가 registry id "shortcutedit" 로 만들어요. 뒷단: sb/keys.cpp (keys.list_all/set_keys/reset_all/name_of/block/add_command/remove_command).
//            Port of ShortcutEdit.qml. 키 입력은 xkb 키 → Qt 키 번호로 바꿔 kglobalaccel 이 쓰는 값과 같게 해요.
#include "../s6ui.h"
#include <cstring>

namespace ds::settings {
namespace {
using namespace ds::ui;
using namespace ds::settings::s6;

// Qt::Key + modifier bits as kglobalaccel stores them
constexpr int64_t kShift = 0x02000000, kCtrl = 0x04000000, kAlt = 0x08000000, kMeta = 0x10000000;

// xkb keysym -> Qt::Key; 0 = none (a modifier alone, or a key this page cannot record)
int64_t qt_key(uint32_t s) {
    if (s >= 'a' && s <= 'z') return s - 'a' + 'A';
    if (s >= 0x20 && s < 0x7f) return s;
    if (s >= 0xa0 && s <= 0xff) return s == 0xdf ? 0xdf : (s >= 0xe0 && s != 0xf7 ? s - 0x20 : s);
    if (s >= 0xffbe && s <= 0xffbe + 34) return 0x01000030 + (s - 0xffbe);   // F1..F35
    switch (s) {
    case 0xff1b: return 0x01000000;   // Escape
    case 0xff09: return 0x01000001;   // Tab
    case 0xfe20: return 0x01000002;   // ISO_Left_Tab (Backtab)
    case 0xff08: return 0x01000003;   // BackSpace
    case 0xff0d: return 0x01000004;   // Return
    case 0xff8d: return 0x01000005;   // KP_Enter
    case 0xff63: return 0x01000006;   // Insert
    case 0xffff: return 0x01000007;   // Delete
    case 0xff13: return 0x01000008;   // Pause
    case 0xff61: return 0x01000009;   // Print
    case 0xff15: return 0x0100000a;   // Sys_Req
    case 0xff50: return 0x01000010;   // Home
    case 0xff57: return 0x01000011;   // End
    case 0xff51: return 0x01000012;   // Left
    case 0xff52: return 0x01000013;   // Up
    case 0xff53: return 0x01000014;   // Right
    case 0xff54: return 0x01000015;   // Down
    case 0xff55: return 0x01000016;   // Prior (PageUp)
    case 0xff56: return 0x01000017;   // Next (PageDown)
    case 0xff67: return 0x01000055;   // Menu
    case 0xff6a: return 0x01000058;   // Help
    case 0xff31: return 0x01001101;   // Hangul
    case 0xff34: return 0x01001104;   // Hangul_Hanja
    case 0x1008ff11: return 0x01000070; case 0x1008ff12: return 0x01000071; case 0x1008ff13: return 0x01000072;   // volume
    case 0x1008ff14: return 0x01000080; case 0x1008ff15: return 0x01000081; case 0x1008ff16: return 0x01000082;
    case 0x1008ff17: return 0x01000083; case 0x1008ff31: return 0x01000085;                                       // media
    case 0x1008ff02: return 0x010000b6; case 0x1008ff03: return 0x010000b7;                                       // brightness
    }
    return 0;
}
bool is_mod_sym(uint32_t s) {
    return (s >= 0xffe1 && s <= 0xffee) || s == 0xfe03 || s == 0xff7f || s == 0xff14 || s == 0xffe5;   // Shift..Hyper, ISO_Level3, NumLock, ScrollLock, CapsLock
}

// the record box of the dialog: takes every key; reports presses through the callbacks
class KeyBox : public Widget {
public:
    std::string text, placeholder;
    bool dim = true;
    std::function<bool(const KeyEvent &)> key_cb;
    std::function<void(const KeyEvent &)> release_cb;
    KeyBox() { fixed_h = 64; }
    bool focusable() const override { return true; }
    Size measure(float w) override { return {w, 64}; }
    bool on_press(float, float, int b) override { if (b == 0x110) focus(); return b == 0x110; }
    bool on_key(const KeyEvent &e) override {
        if (!e.pressed) { if (release_cb) release_cb(e); return true; }
        return key_cb ? key_cb(e) : false;
    }
    void on_focus(bool) override { update(); }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = theme::get();
        c.round(rect, theme::T::rMd, t.field());
        c.border(rect, theme::T::rMd, 1, has_focus() ? t.accent : (t.dark ? Color::white(.10f) : t.fieldBorder()));
        Text tx;
        tx.str = text.empty() ? placeholder : text;
        tx.size = 17;
        tx.weight = Weight::SemiBold;
        const TextLayout &l = tx.at(c.scale(), rect.w - 24);
        c.text(l, rect.x + (rect.w - l.width()) / 2, rect.y + (rect.h - l.height()) / 2 + l.ascent(), dim && text.empty() ? t.text3() : t.text1());
    }
};

class ShortcutEditPage : public Page {
public:
    Json acts = Json::arr(), cur = Json::obj(), groups = Json::arr();
    bool loaded = false, failed = false, busy = false, showAll = false;
    std::string q, openG;
    int64_t blockSeq = 0;
    bool blocked = false;
    int timer = -1;
    TextField *field = nullptr;
    Label *status = nullptr, *more = nullptr, *none = nullptr;
    Box *results = nullptr, *custBox = nullptr, *groupsBox = nullptr;
    Button *resetBtn = nullptr;
    // recording state
    Json edit;
    int64_t capCode = 0, capMods = 0;
    std::string capText, capHint;
    bool capNone = false, keepOld = false;
    KeyBox *capBox = nullptr;
    Label *capWarn = nullptr, *capHintL = nullptr, *capCur = nullptr;
    Dialog *capDlg = nullptr;
    int capTimer = -1;

    ~ShortcutEditPage() override {
        if (timer >= 0) Loop::get().cancel(timer);
        if (capTimer >= 0) Loop::get().cancel(capTimer);
        if (blocked && ctx) ctx->call("keys.block", Json::arr({false, blockSeq + 1}));
    }
    static std::string win_name(std::string s) { return sk::replace_all(std::move(s), "Meta", "Win"); }
    std::string group_name(const std::string &g, const std::string &gn) const {
        static const std::pair<const char *, const char *> names[] = {
            {"delayos", "DelayOS 앱 및 기능"}, {"kwin", "창 및 데스크톱"}, {"plasmashell", "시작, 작업 표시줄, 바탕 화면"},
            {"capture", "화면 캡처 및 녹화 (Spectacle)"}, {"kmix", "소리"}, {"mediacontrol", "미디어 재생"},
            {"ksmserver", "잠금 및 로그아웃"}, {"power", "전원 및 밝기"}, {"kbd", "키보드 레이아웃"}, {"access", "접근성"},
            {"apps", "앱 실행"}, {"custom", "명령 단축키"}};
        for (auto &n : names) if (g == n.first) return tr(n.second);
        return gn.empty() ? g : gn;
    }
    std::string keys_text(const Json &names) const {
        if (!names.size()) return tr("없음");
        std::vector<std::string> v;
        for (size_t k = 0; k < names.size(); k++) v.push_back(win_name(names[k].str()));
        return sk::join(v, ", ");
    }
    static bool same_keys(const Json &a, const Json &b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); i++) {
            bool f = false;
            for (size_t j = 0; j < b.size(); j++) if (a[i].i() == b[j].i()) f = true;
            if (!f) return false;
        }
        return true;
    }
    const Json &now(const std::string &id) const { return cur.has(id) ? cur[id] : Json::none(); }
    // the other action that has this key now
    const Json *owner(int64_t code, const std::string &except) const {
        for (size_t i = 0; i < acts.size(); i++) {
            if (acts[i]["id"].str() == except) continue;
            const Json &c = now(acts[i]["id"].str());
            for (size_t k = 0; k < c["k"].size(); k++) if (c["k"][k].i() == code) return &acts[i];
        }
        return nullptr;
    }
    void merge(const Json &r) {
        if (!r["changed"].size()) return;
        for (size_t k = 0; k < r["changed"].size(); k++) {
            const Json &e = r["changed"][k];
            cur.set(e["id"].str(), Json::obj({{"k", e["k"]}, {"ks", e["ks"]}, {"relogin", e["relogin"]}}));
        }
    }

    void build(Box *b) override {
        auto *head = key(mkrow(b, tr("단축키 바꾸기"), tr("동작을 골라 새 키를 누르면 바로 적용됩니다. Win은 키보드의 Windows 키입니다."), "configure-shortcuts"), "k-change");
        resetBtn = new Button(tr("모두 기본값으로"), [this] { reset_all_dialog(); });
        head->set_control(resetBtn);
        field = b->add<TextField>(tr("동작 또는 키 검색 (예: 최대화, Win+E)"));
        field->glyph = "search";
        field->fixed_w = 320;
        field->halign = Align::Start;
        field->changed = [this](const std::string &t) {
            if (timer >= 0) Loop::get().cancel(timer);
            timer = Loop::get().after(150, guard([this, t] { timer = -1; q = t; rebuild(); }));
        };
        status = b->add<Label>(tr("단축키를 불러오는 중…"), 13);
        status->tone = Tone::Secondary;
        status->wrap = true;
        results = b->add<Box>(Box::Column, 4);
        more = b->add<Label>("", 13);
        more->tone = Tone::Secondary;
        none = b->add<Label>(tr("찾는 단축키가 없습니다."), 13);
        none->tone = Tone::Secondary;
        custBox = b->add<Box>(Box::Column, 4);
        groupsBox = b->add<Box>(Box::Column, 4);
    }
    void shown() override { refresh(); }
    void hidden() override { if (blocked) { blocked = false; ctx->call("keys.block", Json::arr({false, blockSeq + 1})); } }
    void refresh() {
        ctx->call("keys.list_all", Json::arr(), guard([this](const Json &r) {
            loaded = true;
            if (r.has("error") || !(r["ok"].type() == Json::Bool && r["ok"].b())) { failed = true; rebuild(); return; }
            failed = false;
            cur = r["cur"]; groups = r["groups"]; acts = r["items"];
            rebuild();
        }));
    }

    // ---- lists
    bool match(const Json &it, const std::string &f) const {
        if (sk::contains(sk::lower(it["n"].str()), f) || sk::contains(sk::lower(it["s"].str()), f)) return true;
        const Json &c = now(it["id"].str());
        for (size_t k = 0; k < c["ks"].size(); k++) {
            std::string kk = sk::lower(c["ks"][k].str());
            if (sk::contains(kk, f) || sk::contains(sk::lower(win_name(c["ks"][k].str())), f)) return true;
        }
        return false;
    }
    void rebuild() {
        std::string f = sk::lower(sk::strip(q));
        bool ok = loaded && !failed;
        status->set_visible(!loaded || failed);
        status->set_text(!loaded ? tr("단축키를 불러오는 중…") : tr("단축키 목록을 불러오지 못했습니다. 다시 로그인한 뒤 열어 보세요."));
        resetBtn->set_enabled(ok && !busy);
        results->clear(); custBox->clear(); groupsBox->clear();
        size_t found_all = 0, shown_n = 0;
        if (ok && !f.empty()) {
            for (size_t i = 0; i < acts.size(); i++)
                if (match(acts[i], f)) { found_all++; if (shown_n < 60) { act_row(results, acts[i], true); shown_n++; } }
        }
        none->set_visible(ok && !f.empty() && !shown_n);
        more->set_visible(ok && found_all > shown_n);
        more->set_text(fmt2(tr("%1개 중 %2개만 표시합니다. 더 자세히 입력하세요."), std::to_string(found_all), std::to_string(shown_n)));
        if (!ok || !f.empty()) { results->relayout(); return; }
        custBox->add<SectionHeader>(tr("명령 단축키"));
        for (size_t i = 0; i < acts.size(); i++) if (acts[i]["cmd"].truthy()) act_row(custBox, acts[i], false);
        auto *add = mkrow(custBox, tr("명령 단축키 추가"), tr("키를 누르면 실행할 프로그램이나 명령을 정합니다"), "list-add");
        auto *ab = new Button(tr("추가"), [this] { add_dialog(); });
        ab->set_enabled(!busy);
        add->set_control(ab);
        groupsBox->add<SectionHeader>(tr("동작"));
        for (size_t gi = 0; gi < groups.size(); gi++) {
            std::string gid = groups[gi]["g"].str();
            size_t total = 0, hidden_n = 0;
            for (size_t i = 0; i < acts.size(); i++) if (acts[i]["g"].str() == gid) { total++; if (!acts[i]["has"].truthy()) hidden_n++; }
            bool open = openG == gid;
            auto *gr = mkrow(groupsBox, group_name(gid, groups[gi]["gn"].str()), fmt1(tr("동작 %1개"), std::to_string(total)), "input-keyboard");
            gr->expandable = true;
            gr->expanded = open;
            gr->clicked = [this, gid, open] { showAll = false; openG = open ? "" : gid; rebuild(); };
            if (!open) continue;
            for (size_t i = 0; i < acts.size(); i++)
                if (acts[i]["g"].str() == gid && (showAll || acts[i]["has"].truthy())) act_row(groupsBox, acts[i], false);
            if (!showAll && hidden_n) {
                auto *m = mkrow(groupsBox, fmt1(tr("키가 없는 동작 %1개 더 보기"), std::to_string(hidden_n)));
                m->chevron = true;
                m->clicked = [this] { showAll = true; rebuild(); };
            }
        }
        results->relayout();
    }
    void act_row(Box *parent, const Json &act, bool searching) {
        const Json &c = now(act["id"].str());
        bool cmd = act["cmd"].truthy();
        bool changed = !cmd && !same_keys(c["k"], act["d"]);
        std::vector<std::string> p;
        if (searching && !cmd) p.push_back(group_name(act["g"].str(), act["gn"].str()));
        if (cmd) p.push_back(act["x"].str());
        if (changed) p.push_back(fmt1(tr("기본값: %1"), keys_text(act["ds"])));
        if (c["relogin"].truthy()) p.push_back(tr("다시 로그인하면 적용됩니다"));
        auto *row = mkrow(parent, act["n"].str(), sk::join(p, "  ·  "));
        auto *ctl = new Box(Box::Row, 8);
        auto *kl = ctl->add<Label>(keys_text(c["ks"]), 13);
        kl->tone = c["ks"].size() ? Tone::Primary : Tone::Muted;
        kl->valign = Align::Center;
        Json a = act;
        if (changed) { auto *b = ctl->add<Button>(tr("기본값"), [this, a] { reset_one(a); }); b->set_enabled(!busy); }
        auto *eb = ctl->add<Button>(tr("바꾸기"), [this, a] { start_edit(a); });
        eb->set_enabled(!busy);
        if (cmd) { auto *rb = ctl->add<Button>(tr("제거"), [this, a] { remove_dialog(a); }); rb->set_enabled(!busy); }
        row->set_control(ctl);
    }

    // ---- changing keys
    void apply(const Json &it, const Json &keys, bool steal) {
        busy = true;
        rebuild();
        ctx->call("keys.set_keys", Json::arr({it["c"].str(), it["a"].str(), keys, steal}), guard([this](const Json &r) {
            busy = false;
            merge(r);
            rebuild();
            if (!(r["ok"].type() == Json::Bool && r["ok"].b())) {
                ctx->toast(r["conflict"].truthy() ? fmt1(tr("이 키는 이미 '%1'에 쓰이고 있습니다"), r["conflict"].str()) : tr("단축키를 바꾸지 못했습니다"), "g:cross");
                return;
            }
            ctx->toast(r["relogin"].truthy() ? tr("저장했습니다. 다시 로그인하면 적용됩니다") : tr("단축키를 바꿨습니다"), "g:check");
        }));
    }
    void reset_one(const Json &it) {
        const Json *o = nullptr;
        for (size_t i = 0; i < it["d"].size() && !o; i++) o = owner(it["d"][i].i(), it["id"].str());
        if (!o) { apply(it, it["d"], false); return; }
        Json item = it, other = *o;
        Dialog::open(ctx->window(), tr("단축키 충돌"),
                     fmt2(tr("'%1'의 기본 키는 이미 '%2'에 쓰이고 있습니다. 바꾸면 '%2'에서 그 키가 빠집니다."), it["n"].str(), o->operator[]("n").str()),
                     {tr("바꾸기"), tr("취소")}, guard([this, item](int i) { if (i == 0) apply(item, item["d"], true); }), 0, 1);
    }
    void reset_all_dialog() {
        Dialog::open(ctx->window(), tr("모두 기본값으로"), tr("바꾼 단축키를 모두 DelayOS 기본값으로 되돌립니다. 명령 단축키는 그대로 둡니다."),
                     {tr("되돌리기"), tr("취소")}, guard([this](int i) { if (i == 0) reset_all(); }), 0, 1);
    }
    void reset_all() {
        busy = true;
        rebuild();
        ctx->call("keys.reset_all", Json::arr(), guard([this](const Json &r) {
            busy = false;
            merge(r);
            rebuild();
            if (r.has("error")) { ctx->toast(tr("단축키를 되돌리지 못했습니다"), "g:cross"); return; }
            if (!(r["ok"].type() == Json::Bool && r["ok"].b())) ctx->toast(tr("일부 단축키는 되돌리지 못했습니다"), "g:cross");
            else ctx->toast(r["relogin"].truthy() ? tr("기본값으로 되돌렸습니다. 다시 로그인하면 적용됩니다") : tr("모든 단축키를 기본값으로 되돌렸습니다"), "g:check");
        }));
    }

    // ---- recording a key. Global shortcuts are off while the dialog is open (else Win+E would open Files)
    void block_keys(bool on) {
        blockSeq++;
        blocked = on;
        ctx->call("keys.block", Json::arr({on, blockSeq}));
    }
    static std::string mods_text(int64_t m) {
        std::vector<std::string> p;
        if (m & kMeta) p.push_back("Win");
        if (m & kCtrl) p.push_back("Ctrl");
        if (m & kAlt) p.push_back("Alt");
        if (m & kShift) p.push_back("Shift");
        return sk::join(p, "+");
    }
    void cap_update() {
        const Json *own = capCode && !edit.is_null() ? owner(capCode, edit["id"].str()) : nullptr;
        capBox->text = capNone ? tr("키 없음")
                     : capCode ? (capText.empty() ? "…" : win_name(capText))
                     : capMods ? mods_text(capMods) + "+…"
                     : "";
        capBox->placeholder = capBox->has_focus() ? tr("키를 누르세요") : tr("여기를 눌러 키 입력");
        capBox->dim = !(capNone || capCode);
        capBox->update();
        capWarn->set_visible(own != nullptr);
        if (own) capWarn->set_text(fmt2(tr("이 키는 이미 '%1' (%2)에 쓰이고 있습니다. 바꾸면 그 동작에서 이 키가 빠집니다."),
                                       (*own)["n"].str(), group_name((*own)["g"].str(), (*own)["gn"].str())));
        capHintL->set_visible(!capHint.empty() && !own);
        capHintL->set_text(capHint);
    }
    void start_edit(const Json &it) {
        edit = it;
        capCode = 0; capMods = 0; capText.clear(); capNone = false; keepOld = false; capHint.clear();
        auto *box = new Box(Box::Column, 8);
        box->fixed_w = 380;
        capBox = box->add<KeyBox>();
        capBox->key_cb = [this](const KeyEvent &e) { return cap_key(e); };
        capBox->release_cb = [this](const KeyEvent &e) {
            if (!capCode) { capMods = (e.shift ? kShift : 0) | (e.ctrl ? kCtrl : 0) | (e.alt ? kAlt : 0) | (e.super ? kMeta : 0); cap_update(); }
        };
        capCur = box->add<Label>(fmt1(tr("현재 키: %1"), keys_text(now(it["id"].str())["ks"])), 13);
        capCur->tone = Tone::Secondary;
        capCur->wrap = true;
        capWarn = box->add<Label>("", 13);
        capWarn->color = theme::get().danger();
        capWarn->wrap = true;
        capHintL = box->add<Label>("", 13);
        capHintL->tone = Tone::Secondary;
        capHintL->wrap = true;
        if (now(it["id"].str())["k"].size() > 0)
            form_toggle(box, tr("지금 키는 그대로 두고 새 키 추가"), "", false, [this](bool on) { keepOld = on; if (capBox) capBox->focus(); });
        cap_update();
        block_keys(true);
        capDlg = Dialog::open(ctx->window(), it["n"].str(), tr("새 키 조합을 누르세요. Esc: 취소, Backspace: 키 없음"),
                              {tr("저장"), tr("취소")}, guard([this](int i) {
                                  capDlg = nullptr;
                                  capBox = nullptr; capWarn = capHintL = capCur = nullptr;
                                  if (capTimer >= 0) { Loop::get().cancel(capTimer); capTimer = -1; }
                                  block_keys(false);
                                  if (i == 0) save_cap();
                              }), 0, 1, box);
        ctx->window()->set_focus(capBox, true);
        arm_timer();
    }
    // nobody is pressing keys: do not leave the global shortcuts off
    void arm_timer() {
        if (capTimer >= 0) Loop::get().cancel(capTimer);
        capTimer = Loop::get().after(30000, guard([this] { capTimer = -1; if (capDlg) capDlg->finish(1); }));
    }
    // one key press in the record box; false = not ours (a plain Tab moves the focus on)
    bool cap_key(const KeyEvent &e) {
        arm_timer();
        if (e.repeat) return true;
        int64_t m = (e.shift ? kShift : 0) | (e.ctrl ? kCtrl : 0) | (e.alt ? kAlt : 0) | (e.super ? kMeta : 0);
        uint32_t sym = e.sym;
        if (is_mod_sym(sym)) { capMods = m; cap_update(); return true; }
        int64_t k = qt_key(sym);
        if (!k) { capMods = m; cap_update(); return true; }
        if (!m) {
            if (k == 0x01000000) { if (capDlg) capDlg->finish(1); return true; }                       // Escape
            if (k == 0x01000003) { capNone = true; capCode = 0; capText.clear(); capHint.clear(); cap_update(); return true; }   // Backspace
            if (k == 0x01000004 || k == 0x01000005) { if (capDlg) capDlg->finish(0); return true; }     // Enter
            if (k == 0x01000001) return false;                                                           // Tab
        }
        if (k == 0x01000002) {            // Backtab
            if (m == kShift) return false;
            k = 0x01000001; m |= kShift;  // Alt+Shift+Tab, as kglobalaccel stores it
        }
        if (k < 0x01000000) {
            // a letter, digit or symbol needs Ctrl, Alt or Win (else typing would trigger it)
            if (!(m & ~kShift)) {
                capHint = tr("문자 키는 Ctrl, Alt 또는 Win 키와 함께 누르세요");
                capMods = m;
                cap_update();
                return true;
            }
            // a symbol typed with Shift ("!" on Shift+1) is stored without Shift, as KDE does; letters keep it
            if ((m & kShift) && !(k >= 'A' && k <= 'Z')) m &= ~kShift;
        }
        int64_t code = k | m;
        capNone = false; capHint.clear(); capMods = m; capText.clear(); capCode = code;
        cap_update();
        ctx->call("keys.name_of", Json::arr({code}), guard([this, code](const Json &r) {
            if (capCode != code || !capBox) return;
            if (!r["s"].truthy()) { capCode = 0; capHint = tr("이 키는 단축키로 쓸 수 없습니다"); }
            else capText = r["s"].str();
            cap_update();
        }));
        return true;
    }
    void save_cap() {
        Json it = edit;
        if (it.is_null() || busy) return;
        Json keys = Json::arr();
        bool steal = false;
        if (!capNone) {
            if (!capCode || capText.empty()) { ctx->toast(tr("먼저 새 키 조합을 누르세요"), "g:cross"); return; }
            if (keepOld) keys = now(it["id"].str())["k"];
            bool has = false;
            for (size_t i = 0; i < keys.size(); i++) if (keys[i].i() == capCode) has = true;
            if (!has) keys.push(Json((long long)capCode));
            steal = owner(capCode, it["id"].str()) != nullptr;
        }
        apply(it, keys, steal);
    }

    // ---- command shortcuts
    void add_dialog() {
        auto *box = new Box(Box::Column, 8);
        box->fixed_w = 380;
        auto name = std::make_shared<std::string>(), cmd = std::make_shared<std::string>();
        auto dlg = std::make_shared<Dialog *>(nullptr);
        auto *fn = form_field(box, tr("이름 (예: 계산기)"), name.get());
        auto *fc = form_field(box, tr("명령 (예: kcalc)"), cmd.get());
        fn->submitted = [this, fc] { ctx->window()->set_focus(fc, true); };
        fc->submitted = [dlg] { if (*dlg) (*dlg)->finish(0); };
        *dlg = Dialog::open(ctx->window(), tr("명령 단축키 추가"), tr("이름과 실행할 명령을 입력하세요. 다음 단계에서 키를 누릅니다."),
                            {tr("다음"), tr("취소")}, guard([this, dlg, name, cmd](int i) {
                                *dlg = nullptr;
                                std::string n = sk::strip(*name), c = sk::strip(*cmd);
                                if (i != 0 || n.empty() || c.empty() || busy) return;
                                busy = true;
                                ctx->call("keys.add_command", Json::arr({n, c}), guard([this](const Json &r) {
                                    busy = false;
                                    if (!(r["ok"].type() == Json::Bool && r["ok"].b())) { rebuild(); ctx->toast(tr("명령 단축키를 추가하지 못했습니다"), "g:cross"); return; }
                                    merge(r);
                                    acts.push(r["item"]);
                                    rebuild();
                                    start_edit(r["item"]);
                                }));
                            }), 0, 1, box);
        ctx->window()->set_focus(fn, true);
    }
    void remove_dialog(const Json &it) {
        Json item = it;
        Dialog::open(ctx->window(), fmt1(tr("%1 제거"), it["n"].str()), tr("이 명령 단축키를 제거합니다."), {tr("제거"), tr("취소")},
                     guard([this, item](int i) {
                         if (i != 0) return;
                         busy = true;
                         ctx->call("keys.remove_command", Json::arr({item["c"].str()}), guard([this, item](const Json &r) {
                             busy = false;
                             if (!(r["ok"].type() == Json::Bool && r["ok"].b())) { rebuild(); ctx->toast(tr("명령 단축키를 제거하지 못했습니다"), "g:cross"); return; }
                             Json rest = Json::arr();
                             for (size_t k = 0; k < acts.size(); k++) if (acts[k]["id"].str() != item["id"].str()) rest.push(acts[k]);
                             acts = rest;
                             rebuild();
                             ctx->toast(tr("명령 단축키를 제거했습니다"), "g:check");
                         }));
                     }), 0, 1);
    }
};
} // namespace
DS_SETTINGS_PAGE("shortcutedit", ShortcutEditPage);
} // namespace ds::settings
