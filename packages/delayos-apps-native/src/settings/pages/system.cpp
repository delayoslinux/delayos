// 하는 일: 시스템 페이지예요 (설정을 켜면 처음 보이는 화면). PC 이름과 모델, 업데이트 상태, 하위 페이지로 가는 줄.
// 부르는 곳: app.cpp 가 registry id "system" 으로 만들어요 (DS_SETTINGS_PAGE). 뒷단: sb/system.cpp.
// Port of qml/pages/System.qml.
#include "../components.h"
#include "../s5util.h"
#include "ui/edit.h"
#include "ui/theme.h"

namespace ds::settings {
namespace {
using namespace ds::ui;

// Qt.lighter(c, f) for these accent colours: every channel times f (the value of HSV, hue kept)
Color lighter(Color c, float f) {
    auto m = [f](uint8_t v) { return uint8_t(std::min(255.f, v * f + .5f)); };
    return {m(c.r), m(c.g), m(c.b), c.a};
}

// "이름 바꾸기": accent text link (hover lighter, hand cursor, Enter/Space)
class Link : public Widget {
public:
    std::function<void()> clicked;
    explicit Link(std::string t) { t_.str = std::move(t); t_.size = 13; }
    bool focusable() const override { return true; }
    uint32_t cursor_shape() const override { return 9; }
    Size measure(float) override { return {t_.at(scale()).width() + 2, 20}; }
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { return b == 0x110; }
    void on_click(float, float, int b) override { if (b == 0x110 && clicked) clicked(); }
    bool on_key(const KeyEvent &e) override {
        if (e.pressed && (e.sym == XKB_KEY_Return || e.sym == XKB_KEY_space || e.sym == XKB_KEY_KP_Enter)) { if (clicked) clicked(); return true; }
        return false;
    }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = theme::get();
        const TextLayout &l = t_.at(c.scale());
        Color col = t.accentText();
        if (hovered()) col = lighter(col, 1.15f);
        c.text(l, rect.x, rect.y + round((rect.h - l.height()) / 2) + l.ascent(), col);
        if (focus_visible()) c.border(rect.inset(-4), 6, 2, t.accent);
    }
private:
    Text t_;
};

// the update status block: 34 px tile with the update icon, title, last result; click opens 업데이트 및 드라이버
class UpdateBlock : public Widget {
public:
    std::function<void()> clicked;
    UpdateBlock() { a_.str = tr("업데이트 및 드라이버"); a_.size = 13; a_.weight = Weight::SemiBold; b_.size = 12; b_.str = tr("아직 확인하지 않음"); }
    void set(const std::string &s) { b_.str = s; relayout(); }
    bool focusable() const override { return true; }
    uint32_t cursor_shape() const override { return 9; }
    Size measure(float) override { return {std::max(a_.at(scale()).width(), b_.at(scale()).width()) + 46 + 20, 46}; }
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { return b == 0x110; }
    void on_click(float, float, int b) override { if (b == 0x110 && clicked) clicked(); }
    bool on_key(const KeyEvent &e) override {
        if (e.pressed && (e.sym == XKB_KEY_Return || e.sym == XKB_KEY_space || e.sym == XKB_KEY_KP_Enter)) { if (clicked) clicked(); return true; }
        return false;
    }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = theme::get();
        Rect bg{rect.x - 8, rect.y, rect.w + 8, rect.h};
        if (hovered()) c.round(bg, theme::T::rSm, t.hoverSoft());
        if (focus_visible()) c.border(bg, theme::T::rSm, 2, t.accent);
        Rect tile{rect.x, rect.y + 6, 34, 34};
        c.round(tile, theme::T::rSm, t.dark ? Color::rgb(0x2B2E37) : Color::rgb(0xEAEAED));
        draw_icon(c, "/usr/share/delayos/apps/settings/qml/glyphs/nav-update.svg", {tile.x + 7, tile.y + 7, 20, 20});
        const TextLayout &la = a_.at(c.scale()), &lb = b_.at(c.scale());
        float h = la.height() + 1 + lb.height(), y = rect.y + (rect.h - h) / 2, x = rect.x + 46;
        c.text(la, x, y + la.ascent(), t.text1());
        c.text(lb, x, y + la.height() + 1 + lb.ascent(), t.text2());
    }
private:
    Text a_, b_;
};

class SystemPage : public Page {
public:
    Label *host = nullptr, *model = nullptr;
    UpdateBlock *upd = nullptr;
    std::string hostname;

    void build(Box *b) override {
        auto *head = b->add<Box>(Box::Row, 22);
        Widget *thumb = make_preview_thumb ? make_preview_thumb(ctx, 178, 110) : nullptr;
        if (thumb) head->adopt(thumb);
        else {
            auto *ph = head->add<Box>(Box::Column, 0);
            ph->fixed_w = 178; ph->fixed_h = 110; ph->radius = theme::T::rMd;
            ph->bg = theme::get().dark ? Color::rgb(0x16283C) : Color::rgb(0xDCE8F0);
        }
        auto *col = head->add<Box>(Box::Column, 3);
        col->valign = Align::Center;
        host = col->add<Label>("…", 20, Weight::SemiBold);
        model = col->add<Label>("", 13);
        model->tone = Tone::Secondary;
        col->add<Spacer>(3, 0);
        auto *ln = col->add<Link>(tr("이름 바꾸기"));
        ln->clicked = [this] { open_rename(); };
        key(ln, "rename");   // search: "PC 이름 바꾸기" opens the dialog
        renames_.push_back(ln);

        b->add<Spacer>(23, 0);
        upd = b->add<UpdateBlock>();
        upd->halign = Align::Start;
        upd->clicked = [this] { ctx->navigate("update"); };
        b->add<Spacer>(26, 0);

        struct R { const char *key, *icon, *title, *sub, *to; };
        static const R rows[] = {
            {"display", "g:monitor", "디스플레이", "해상도, 배율, 새로 고침 빈도, 야간 모드", "display"},
            {"", "audio-volume-high", "소리", "볼륨, 출력 및 입력 장치", "sound"},
            {"", "notifications", "알림", "앱 알림, 방해 금지", "notifications"},
            {"", "battery-full", "전원 및 배터리", "전원 모드, 게임 모드, 화면 및 절전", "power"},
            {"", "drive-harddisk", "저장소", "사용 공간, 임시 파일 정리", "storage"},
            {"", "configure", "도구", "시스템 옵션, DNS 서버, 업데이트 문제 해결", "tools"},
            {"", "preferences-desktop-accessibility", "접근성", "텍스트 크기, 돋보기, 색 필터, 키보드", "accessibility"},
            {"", "view-refresh", "복구", "이 PC 초기화, 고급 시작 옵션, 시스템 스냅샷", "recovery"},
            {"", "help-about", "정보", "장치 사양, PC 이름 바꾸기, DelayOS 버전", "about"},
        };
        for (auto &r : rows) {
            std::string ic = r.icon;
            auto *row = b->add<SettingsRow>(tr(r.title), tr(r.sub), sk::starts(ic, "g:") ? ic.substr(2) : "");
            row->set_card(true);
            row->set_subtitle_lines(2);
            if (!sk::starts(ic, "g:")) row->tile_icon = s5::tint_name(ic);
            row->chevron = true;
            std::string to = r.to;
            row->clicked = [this, to] { ctx->navigate(to); };
            if (*r.key) key(row, r.key);
        }
    }

    // flash on the "rename" key opens the dialog (QML highlight() = openRename)
    void flash(Widget *w) override {
        for (auto *r : renames_) if (r == w) { open_rename(); return; }
        Page::flash(w);
    }

    void shown() override {
        ctx->call("system.device", Json::arr(), guard([this](const Json &r) {
            if (r.has("error")) return;
            hostname = r["hostname"].str();
            host->set_text(hostname.empty() ? "…" : hostname);
            model->set_text(r["model"].str());
        }));
        ctx->call("system.update_status", Json::arr(), guard([this](const Json &r) {
            if (!r["text"].str().empty()) upd->set(r["text"].str());
        }));
    }

    void open_rename(const std::string *init = nullptr, const std::string &err = "") {
        if (busy_) return;
        auto *f = new TextField("", {});
        f->fixed_h = 34;
        f->set_text(init ? *init : hostname);
        f->select_all();
        auto acc = std::make_shared<Dialog *>(nullptr);
        f->submitted = [acc] { if (*acc) (*acc)->finish(0); };
        *acc = Dialog::open(ctx->window(), tr("PC 이름 바꾸기"),
                            err.empty() ? tr("문자, 숫자, 하이픈(-)을 사용할 수 있습니다. 네트워크에서 이 이름으로 보입니다.") : err,
                            {tr("이름 바꾸기"), tr("취소")},
                            guard([this, f, acc](int i) { *acc = nullptr; if (i == 0) accept(f->text()); }), 0, 1, f);
        ctx->window()->set_focus(f, true);
    }

    // letters, digits and hyphens only, no hyphen at either end, at most 63 (a Korean name became "--PC" once)
    void accept(const std::string &raw) {
        std::string t = sk::strip(raw), n;
        for (size_t i = 0; i < t.size();) {
            unsigned char c = (unsigned char)t[i];
            size_t len = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
            n += (len == 1 && (isalnum(c) || c == '-')) ? char(c) : '-';
            i += len;
        }
        size_t a = n.find_first_not_of('-'), z = n.find_last_not_of('-');
        n = a == std::string::npos ? "" : n.substr(a, z - a + 1);
        if (n.size() > 63) n.resize(63);
        if (n.empty()) { open_rename(&raw, tr("영문, 숫자, 하이픈(-)만 쓸 수 있습니다")); return; }
        busy_ = true;
        ctx->call("system.rename", Json::arr({n}), guard([this, n](const Json &r) {
            busy_ = false;
            if (r["ok"].truthy()) { hostname = n; host->set_text(n); ctx->toast(tr("PC 이름을 바꿨습니다"), ""); }
            else ctx->toast(tr("PC 이름을 바꾸지 못했습니다"), "g:cross");
        }));
    }
private:
    std::vector<Widget *> renames_;
    bool busy_ = false;
};
} // namespace
DS_SETTINGS_PAGE("system", SystemPage);
} // namespace ds::settings
