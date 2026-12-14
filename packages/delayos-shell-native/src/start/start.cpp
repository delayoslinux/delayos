// 하는 일: 시작 메뉴 팝업 "start" (예전 org.delayos.start + StartPanel.qml). 검색 칸, 고정된 앱 11 개, 추천(최근 문서),
//          검색 결과(가장 일치하는 항목), 모든 앱 목록, 사용자 단추와 전원 메뉴. 키보드만으로 다 쓸 수 있어요 (ST-33..37).
//          바뀐 칸만 다시 그리고, 움직임(창 바뀜, 선택 막대, 누름 크기)은 그동안만 프레임을 받아요.
// 부르는 곳: 팝업 등록부 (DS_POPUP "start"), 바의 시작 단추, Meta 키, delay-shell toggle|show|hide|query start,
//          delay-shell query start-allapps list|grid (모든 앱 모양).
#include "bus/bus.h"
#include "core/config.h"
#include "core/i18n.h"
#include "core/launch.h"
#include "core/loop.h"
#include "gfx/image.h"
#include "search/apps.h"
#include "search/calc.h"
#include "search/engine.h"
#include "search/field.h"
#include "search/ime.h"
#include "search/kit.h"
#include "search/rows.h"
#include "start/unload.h"
#include "wl/protocols.h"
#include "wl/wl.h"
#include "start/applist.h"
#include "power/powermenu.h"
#include "power/menu.h"
#include "bar/bar.h"
#include "start/recent.h"
#include "ui/popup.h"
#include <algorithm>
#include <memory>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <pwd.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ds {
namespace {
constexpr float kW = 640;
constexpr int kCols = 6;
constexpr float kGridX = 23, kGridY = 124, kCellW = 99, kCellH = 97;
constexpr int kPins = 11;
const char *const kPinKeys[kPins] = {"files", "store", "notepad", "calculator", "settings", "taskmanager",
                                     "android", "terminal", "snip", "drivers", "welcome"};

std::string g_style;   // All-apps style: "list" | "grid" (ST-27)
std::string read_style() {
    for (std::string f : {std::string(getenv("HOME") ? getenv("HOME") : "") + "/.config/delayos/StartAllApps.qml",
                          std::string("/etc/delayos/StartAllApps.qml")}) {
        FILE *fp = fopen(f.c_str(), "re");
        if (!fp) continue;
        char buf[512];
        size_t n = fread(buf, 1, sizeof buf - 1, fp);
        fclose(fp);
        buf[n] = 0;
        if (const char *s = strstr(buf, "style")) {
            if (strstr(s, "\"grid\"") || strstr(s, "'grid'")) return "grid";
            if (strstr(s, "\"list\"") || strstr(s, "'list'")) return "list";
        }
    }
    return "list";
}
const std::string &style() { if (g_style.empty()) g_style = read_style(); return g_style; }

// ST-15: DelayOS labels for the KDE fallbacks of the pins
const char *pin_label(int i) {
    static const char *const L[kPins] = {N_("File Explorer"), N_("Delay Store"), N_("Notepad"), N_("Calculator"), N_("Settings"),
                                         N_("Task Manager"), N_("Android apps"), N_("Terminal"), N_("Snipping Tool"), N_("Drivers"),
                                         N_("App support")};
    return _(L[i]);
}

enum class Focus { Field, Chip, Grid, Power, List };
enum class Pane { Home, All, Results };

class Start : public Popup {
public:
    Start() : Popup([] {
        LayerSpec s;
        s.anchor = LayerSpec::AnchorBottom;
        s.width = int(kW);
        s.height = 628;
        s.margin[2] = 86;
        s.exclusive = -1;          // margins count from the screen edge, not from the dock's reserved strip
        s.ns = "delayos-popup";
        return s;
    }()) {
        auto inv = [this](const Rect &r) { invalidate(r); };
        list_.invalidate = inv;
        all_.invalidate = inv;
        power_.invalidate = inv;
        all_.launch = [this](const apps::App &a) { close(); apps::launch(a); };
        power_.on_action = [this] { close(); };
        power_.on_closed = [this] { invalidate(power_rect()); };
        field_.changed = [this] { text_changed(); };
        field_.moved = [this] { invalidate(field_rect()); ime::update(this); };
        ime::attach(this, [this]() -> TextField * { return &field_; }, [this] { if (focus_ != Focus::Field) set_focus(Focus::Field); });
        apps_conn_ = apps::changed.connect([this] { apps_changed(); });
        rates_conn_ = calc::rates_changed.connect([this] { if (visible() && searching()) refresh_results(); });
        hover_k_.resize(kPins);
        for (auto &k : hover_k_) k.set(1);
        load_user();
        docs_ = recent::load(6);
    }
    ~Start() override {
        ime::detach(this);
        apps::changed.disconnect(apps_conn_);
        calc::rates_changed.disconnect(rates_conn_);
    }

    void opened() override {
        unload::cancel("start");
        place();
        // ST-06 / ST-07: cleared search, first result, grid cursor 0, home pane, list at the top; hidden pins re-read
        field_.clear();
        all_open_ = false;
        all_.reset();
        grid_cur_ = 0;
        focus_ = Focus::Field;
        field_.focused = true;
        power_.close();
        resolve_pins();
        pane_k_.set(1);
        cur_pane_ = pane();
        invalidate();
    }
    void about_to_hide() override {
        power_.close();
        if (tile_menu_) tile_menu_->dismiss();
        // ST-08: the recommended list is refreshed when Start closes
        Loop::get().defer([this] { docs_ = recent::load(6); doc_lay_ok_ = false; });
        unload::later("start");   // buffers go back 20 s after closing (reopen repaints in ~1 ms)
    }

    void query(std::string_view text) override { field_.set_text(text); }   // ST-05: cursor at the end

    void resized() override {
        const float s = scale();
        if (visible()) place();
        field_.layout(theme::T::fsBody, s);
        kit::set_text(placeholder_, _("Search apps, files and the web"), theme::T::fsBody, Weight::Normal, s);
        kit::set_text(h_pinned_, _("Pinned"), theme::T::fsBody, Weight::SemiBold, s);
        kit::set_text(h_rec_, kit::tr_ctx("start\004Recommended", "Recommended"), theme::T::fsBody, Weight::SemiBold, s);
        kit::set_text(h_best_, _("Best match"), theme::T::fsBody, Weight::SemiBold, s);
        kit::set_text(h_all_, _("All apps"), theme::T::fsBody, Weight::SemiBold, s);
        kit::set_text(chip_all_, _("All apps"), theme::T::fsSmall, Weight::Medium, s);
        kit::set_text(chip_back_, _("Back"), theme::T::fsSmall, Weight::Medium, s);
        kit::set_text(rec_empty_, _("Files you open will appear here."), theme::T::fsSmall, Weight::Normal, s);
        kit::set_text(user_name_, user_, theme::T::fsBody, Weight::SemiBold, s, 300);
        kit::set_text(user_letter_, user_initial_, theme::T::fsBody, Weight::SemiBold, s);
        for (int i = 0; i < kPins; i++) pin_lay_ok_[i] = false;
        doc_lay_ok_ = false;
        list_.scale_changed(s);
        all_.scale_changed(s);
        if (avatar_) { pixman_image_unref(avatar_); avatar_ = nullptr; }
        avatar_tried_ = false;
        configure_layout();
    }

    bool animating() override {
        bool a = list_.tick();
        a |= all_.tick();
        if (pane_k_.running()) { a = true; invalidate(Rect{0, 70, kW, float(h_) - 70 - 57}); }
        for (int i = 0; i < kPins; i++) if (hover_k_[size_t(i)].running()) { a = true; invalidate(tile_rect(i)); }
        if (ring_.running()) { a = true; invalidate(ring_area()); }
        return a;
    }

    void paint(Canvas &c, const Rect &dirty) override {
        kit::Prof prof_("paint-start");
        const kit::Pal &p = kit::pal();
        const float W = kW, H = float(h_);
        kit::frame(c, W, H, theme::T::rXl);
        // ---- search field (ST-09)
        Rect fr = field_rect();
        c.round(fr, theme::T::rSm, p.dark ? Color::white(.08f) : Color::white(.55f));
        if (focus_ == Focus::Field) c.border(fr, theme::T::rSm, 1, p.accent);
        kit::glyph(c, "search", fr.x + 14 + 8, fr.y + fr.h / 2, 16, p.text2);
        field_.focused = focus_ == Focus::Field;
        field_.paint(c, Rect{fr.x + 14 + 16 + 10, fr.y, fr.w - 14 - 16 - 10 - 12, fr.h}, dirty, p.text1, p.text3, p.accentSoft, &placeholder_);
        // ---- the pane
        Pane pn = pane();
        float k = pane_k_.value();
        float from = pn == Pane::Results ? .85f : .5f;
        float alpha = from + (1 - from) * k, dy = 6 * (1 - k);
        if (pn == Pane::Home) paint_home(c, dirty, alpha, dy);
        else if (pn == Pane::All) paint_all(c, dirty, alpha, dy);
        else paint_results(c, dirty, alpha, dy);
        // ---- footer (ST-28..30)
        paint_footer(c, dirty);
        power_.paint(c, dirty);
        paint_ring(c);
    }

    // ------------------------------------------------------------------ keys
    void key(const KeyEvent &e) override {
        if (!e.pressed) return;
        if (power_.visible()) {
            power_.key(e);
            if (!power_.visible()) set_focus(Focus::Power);   // PM-07: back to the owner
            return;
        }
        bool printable = !e.ctrl && !e.alt && !e.super && e.utf8[0] && uint8_t(e.utf8[0]) >= 0x20 && e.utf8[0] != 0x7F;
        if (e.sym == XKB_KEY_Escape) { escape(); return; }
        bool tab = e.sym == XKB_KEY_Tab && !e.shift, btab = e.sym == XKB_KEY_ISO_Left_Tab || (e.sym == XKB_KEY_Tab && e.shift);
        bool act = (e.sym == XKB_KEY_Return || e.sym == XKB_KEY_KP_Enter || e.sym == XKB_KEY_space) && !e.repeat;
        bool srch = searching();
        switch (focus_) {
        case Focus::Field:
            if (e.sym == XKB_KEY_Down) {
                if (srch) list_.move(1, false);
                else if (all_open_) { set_focus(Focus::List); all_.focus_first(); }
                else set_focus(Focus::Grid);
                return;
            }
            if (e.sym == XKB_KEY_Up) { if (srch) list_.move(-1, false); return; }
            // PgDn/PgUp with the list open: into the list and a page down/up (G11: they went to the empty field)
            if (all_open_ && !srch && (e.sym == XKB_KEY_Page_Down || e.sym == XKB_KEY_Page_Up)) {
                set_focus(Focus::List);
                all_.focus_first();
                if (e.sym == XKB_KEY_Page_Down) all_.key(e);
                return;
            }
            if (tab) {
                if (srch) list_.move(1, false);
                else set_focus(Focus::Chip);
                return;
            }
            if (btab) { if (!srch) set_focus(Focus::Power); return; }
            if (e.sym == XKB_KEY_Return || e.sym == XKB_KEY_KP_Enter) { if (srch) activate_result(list_.selected()); return; }
            field_.key(e);
            return;
        case Focus::Chip:
            if (act) { chip_clicked(); return; }
            if (tab || e.sym == XKB_KEY_Down) {
                if (all_open_) { set_focus(Focus::List); all_.focus_first(); } else set_focus(Focus::Grid);
                return;
            }
            if (btab || e.sym == XKB_KEY_Up) { set_focus(Focus::Field); return; }
            break;
        case Focus::Grid: {
            int n = pins_shown(), g = grid_cur_;
            if (n == 0) { set_focus(Focus::Field); return; }
            switch (e.sym) {
            case XKB_KEY_Left: g = std::max(0, g - 1); break;
            case XKB_KEY_Right: g = std::min(n - 1, g + 1); break;
            case XKB_KEY_Up: if (g < kCols) { set_focus(Focus::Field); return; } g -= kCols; break;
            case XKB_KEY_Down: if (g + kCols >= n) { if (g / kCols == (n - 1) / kCols) { set_focus(Focus::Power); return; } g = n - 1; } else g += kCols; break;
            case XKB_KEY_Home: g = 0; break;
            case XKB_KEY_End: g = n - 1; break;
            default:
                if (act) { launch_pin(g); return; }
                if (tab) { set_focus(Focus::Power); return; }
                if (btab) { set_focus(Focus::Chip); return; }
                goto other;
            }
            if (g != grid_cur_) { int o = grid_cur_; grid_cur_ = g; invalidate(tile_rect(o)); move_ring(tile_rect(g), theme::T::rMd); }
            return;
        }
        case Focus::Power:
            if (act) { open_power(); return; }
            if (e.sym == XKB_KEY_Up || e.sym == XKB_KEY_Left) {
                if (srch) set_focus(Focus::Field);
                else if (all_open_) { set_focus(Focus::List); all_.focus_first(); }
                else set_focus(Focus::Grid);
                return;
            }
            if (tab) { set_focus(Focus::Field); return; }
            if (btab) { set_focus(all_open_ ? Focus::List : Focus::Grid); if (all_open_) all_.focus_first(); return; }
            break;
        case Focus::List:
            switch (all_.key(e)) {
            case AppList::Out::ToField: set_focus(Focus::Field); return;
            case AppList::Out::ToPower: set_focus(Focus::Power); return;
            case AppList::Out::ToBack: set_focus(Focus::Chip); return;
            case AppList::Out::TypeAhead: break;
            case AppList::Out::Used: return;
            case AppList::Out::None: return;
            }
            break;
        }
    other:
        // ST-37: type-ahead from a tile, the chip, the list or the power button
        if (printable) { set_focus(Focus::Field); field_.insert(e.utf8); }
    }

    // ------------------------------------------------------------------ pointer
    void pointer_motion(float x, float y) override {
        px_ = x; py_ = y;
        if (power_.visible()) { power_.pointer_motion(x, y); if (power_.bounds().contains(x, y)) return; }
        Pane pn = pane();
        int t = -1;
        if (pn == Pane::Home) {
            for (int i = 0; i < pins_shown(); i++) if (tile_hit(i).contains(x, y)) t = i;
            set_hover_tile(t);
            int d = -1;
            for (int i = 0; i < int(docs_.size()) && i < doc_slots(); i++) if (doc_rect(i).contains(x, y)) d = i;
            if (d != doc_hover_) { int o = doc_hover_; doc_hover_ = d; if (o >= 0) invalidate(doc_rect(o)); if (d >= 0) invalidate(doc_rect(d)); }
        } else if (pn == Pane::Results) list_.pointer_motion(x, y);
        else all_.pointer_motion(x, y);
        set_flag(chip_hover_, pn != Pane::Results && chip_rect().contains(x, y), chip_rect());
        bool uh = user_rect().contains(x, y);
        if (uh != user_hover_) Wl::get().set_cursor(uh ? WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER : WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT);   // ST-29
        set_flag(user_hover_, user_rect().contains(x, y), user_rect());
        set_flag(power_hover_, power_rect().contains(x, y), power_rect());
    }
    void pointer_leave() override {
        set_hover_tile(-1);
        if (doc_hover_ >= 0) { invalidate(doc_rect(doc_hover_)); doc_hover_ = -1; }
        list_.pointer_leave();
        all_.pointer_leave();
        set_flag(chip_hover_, false, chip_rect());
        set_flag(user_hover_, false, user_rect());
        set_flag(power_hover_, false, power_rect());
    }
    void pointer_button(uint32_t b, bool pressed, float x, float y) override {
        if (power_.visible()) {
            if (power_.pointer_button(b, pressed, x, y)) return;
            if (!power_.visible()) return;   // that press closed it
        }
        if (b == 0x111) {   // BTN_RIGHT on a pinned tile: its menu (G11)
            if (!pressed && pane() == Pane::Home)
                for (int i = 0; i < pins_shown(); i++) if (tile_hit(i).contains(x, y)) { tile_menu(i, x, y); return; }
            return;
        }
        if (b != 0x110) return;
        Pane pn = pane();
        if (pressed) {
            press_tile_ = -1;
            if (pn == Pane::Home) for (int i = 0; i < pins_shown(); i++) if (tile_hit(i).contains(x, y)) press_tile_ = i;
            if (press_tile_ >= 0) { hover_k_[size_t(press_tile_)].go(.9f, theme::get().ms(theme::T::fastMs)); invalidate(tile_rect(press_tile_)); }
            if (field_rect().contains(x, y)) set_focus(Focus::Field);
            if (pn == Pane::All) all_.pointer_button(b, true, x, y);
            return;
        }
        int pt = press_tile_;
        press_tile_ = -1;
        if (pt >= 0) {
            hover_k_[size_t(pt)].go(pt == hover_tile_ ? 1.06f : 1.f, theme::get().ms(theme::T::fastMs));
            if (tile_hit(pt).contains(x, y)) { launch_pin(pt); return; }
        }
        if (pn != Pane::Results && chip_rect().contains(x, y)) { chip_clicked(); return; }
        if (user_rect().contains(x, y)) { close(); launch::run({"delay-settings", "accounts"}); return; }
        if (power_rect().contains(x, y)) { open_power(); return; }
        if (pn == Pane::Home) {
            for (int i = 0; i < int(docs_.size()) && i < doc_slots(); i++)
                if (doc_rect(i).contains(x, y)) { std::string path = docs_[size_t(i)].path; close(); launch::run({"xdg-open", path}); return; }
        } else if (pn == Pane::Results) {
            int i = list_.hit(x, y);
            if (i >= 0) activate_result(i);
        } else all_.pointer_button(b, false, x, y);
    }
    void pointer_axis(float, float dy) override { if (pane() == Pane::All) all_.axis(dy); }

private:
    TextField field_;
    TextLayout placeholder_, h_pinned_, h_rec_, h_best_, h_all_, chip_all_, chip_back_, rec_empty_, user_name_, user_letter_;
    ResultList list_;
    AppList all_;
    power::Menu power_;
    std::vector<const apps::App *> pins_;
    std::vector<int> pin_idx_;          // pin -> key index (for the label)
    TextLayout pin_lay_[kPins];
    bool pin_lay_ok_[kPins] = {};
    std::vector<recent::Doc> docs_;
    TextLayout doc_name_[6], doc_where_[6];
    bool doc_lay_ok_ = false;
    std::vector<kit::Tween> hover_k_;
    kit::Tween pane_k_, ring_;
    Rect ring_rect_{};
    float ring_r_ = 0;
    Pane cur_pane_ = Pane::Home;
    Focus focus_ = Focus::Field;
    bool all_open_ = false;
    int grid_cur_ = 0, hover_tile_ = -1, press_tile_ = -1, doc_hover_ = -1;
    bool chip_hover_ = false, user_hover_ = false, power_hover_ = false;
    float px_ = -1, py_ = -1;
    int max_rows_ = 6;
    int apps_conn_ = 0, rates_conn_ = 0;
    std::string user_, user_initial_, face_;
    pixman_image_t *avatar_ = nullptr;
    bool avatar_tried_ = false;

    // ---------------------------------------------------------------- geometry
    Rect field_rect() const { return Rect{23, 16, 594, 43}; }
    float chip_w() const {
        const TextLayout &t = all_open_ && !searching() ? chip_back_ : chip_all_;
        return 11 + t.width() + 4 + 12 + 11;
    }
    Rect chip_rect() const { float w = chip_w(); return Rect{617 - w, 87, w, 26}; }
    Rect tile_cell(int i) const { return Rect{kGridX + (i % kCols) * kCellW, kGridY + (i / kCols) * kCellH, kCellW, kCellH}; }
    Rect tile_rect(int i) const { Rect c = tile_cell(i); return Rect{c.x + (kCellW - 72) / 2 - 4, c.y + 8, 80, kCellH - 8}; }
    Rect tile_hit(int i) const { return tile_cell(i).inset(12); }   // ST-12: click area inset 12
    float footer_y() const { return float(h_) - 57; }
    // a very short screen (200 % of 1280x800 = 400 logical px) has room for one row of pins only; rows that
    // would run under the footer are left out (All apps still lists them)
    int pins_shown() const {
        int rows = std::max(1, int((footer_y() - kGridY) / kCellH));
        return std::min(int(pins_.size()), rows * kCols);
    }
    Rect user_rect() const { return Rect{19, footer_y() + 1 + 8, std::max(120.f, 8 + 28 + 10 + user_name_.width() + 12), 40}; }
    Rect power_rect() const { return Rect{kW - 19 - 32, footer_y() + 1 + 12, 32, 32}; }
    float rec_h() const { return std::min(168.f, float(h_) - 56 - 386); }
    int doc_slots() const { float h = rec_h(); return h < 56 ? 0 : int(h / 56) * 2; }
    Rect doc_rect(int i) const { return Rect{23 + (i % 2) * 297.f, 386 + (i / 2) * 56.f, 293, 52}; }
    Rect ring_area() const { return Rect{ring_rect_.x - 8, ring_rect_.y - 8, ring_rect_.w + 16, ring_rect_.h + 16}; }

    bool searching() const {
        const std::string &d = field_.display();
        return d.find_first_not_of(" \t") != std::string::npos;   // ST-10 (includes the composing syllable)
    }
    Pane pane() const { return searching() ? Pane::Results : all_open_ ? Pane::All : Pane::Home; }

    // G11: right-click on a pinned tile: Open, Pin to / Unpin from taskbar (the dock's own list, delayosrc [Dock]).
    // The dock's menu kind, owned by Start: Start keeps the keyboard and stays open under it
    std::unique_ptr<s3::Menu> tile_menu_;
    void tile_menu(int i, float x, float y) {
        if (i < 0 || i >= int(pins_.size())) return;
        std::string id = pins_[size_t(i)]->id;
        auto raw = config::get_list("delayosrc", "Dock", "launchers");
        std::string want = "applications:" + id + ".desktop";
        bool pinned = false;
        for (auto &e : raw) if (e.find(want) != std::string::npos) pinned = true;
        std::vector<s3::MenuItem> v;
        s3::MenuItem open;
        open.text = _("Open"); open.glyph = "window";
        open.act = [this, i] { launch_pin(i); };
        v.push_back(std::move(open));
        s3::MenuItem pin;
        pin.text = pinned ? _("Unpin from taskbar") : _("Pin to taskbar");
        pin.glyph = pinned ? "pin-off" : "pin";
        pin.act = [id, want, pinned] {
            auto l = config::get_list("delayosrc", "Dock", "launchers");
            std::vector<std::string> ids;
            for (auto &e : l) {
                size_t a = 0;
                while (a <= e.size()) {
                    size_t b = e.find(',', a);
                    if (b == std::string::npos) b = e.size();
                    std::string s = e.substr(a, b - a);
                    while (!s.empty() && s.front() == ' ') s.erase(0, 1);
                    while (!s.empty() && s.back() == ' ') s.pop_back();
                    if (!s.empty() && s != want) ids.push_back(s);
                    a = b + 1;
                }
            }
            if (!pinned) ids.push_back(want);
            std::string out;
            for (auto &s : ids) { if (!out.empty()) out += ','; out += s; }
            config::set("delayosrc", "Dock", "launchers", out);
            bar::config_changed.emit();
        };
        v.push_back(std::move(pin));
        if (!tile_menu_) tile_menu_ = std::make_unique<s3::Menu>();
        kit::Size sc = kit::screen_of(*this);
        s3::MenuStyle st = s3::MenuStyle::tray();
        // output-logical: Start is centred, its bottom 86 px above the screen bottom
        float ox = (sc.w - kW) / 2 + x, oy = sc.h - 86 - float(h_) + y;
        int left = int(std::clamp(ox, 8.f, sc.w - st.width - 8));
        int top = int(std::clamp(oy, 8.f, sc.h - 86 - 12.f - 80.f));
        tile_menu_->popup(std::move(v), st, LayerSpec::AnchorTop | LayerSpec::AnchorLeft, left, top, this, output(), true);
    }

    kit::Placed placed_;
    void place() {
        kit::Size sc = kit::screen_of(*this);
        // ST-03: 22 px above the dock top (64), never over the dock. A short screen makes Start shorter (추천 first,
        // then pin rows: pins_shown); below the top bar + 6 while search + one pin row + the footer (278 px) fit,
        // on the shortest screens (1366x768 at 200 %: 384 px) over the top bar, 6 px from the screen top.
        int bottom = 86;
        float H = std::min(628.f, sc.h - bottom - 34);
        if (H < 278) H = std::min(278.f, sc.h - bottom - 6);
        int Hi = std::max(1, int(H));
        if (!placed_.changed(int(kW), Hi, 0, 0, bottom, 0)) return;
        set_size(int(kW), Hi);
        set_margin(0, 0, bottom, 0);
    }

    void configure_layout() {
        float H = float(h_);
        // ST-22: maxRows = clamp(floor((H - 178) / 60) - 1, 2, 6), plus the web row
        max_rows_ = std::clamp(int(std::floor((H - 178) / 60)) - 1, 2, 6);
        list_.configure(23, 122, 594, max_rows_ + 1, ResultList::Style{56, 60, 36, 36, 12});
        all_.configure(Rect{23, 118, 600, H - 60 - 118});
        // a query that came before the first layout (delay-shell query start 'text' on a fresh shell) had no slots
        if (searching()) refresh_results();
    }

    // ---------------------------------------------------------------- state changes
    void set_flag(bool &f, bool v, const Rect &r) { if (f != v) { f = v; invalidate(r); } }

    void set_hover_tile(int t) {
        if (t == hover_tile_) return;
        const auto &th = theme::get();
        if (hover_tile_ >= 0 && hover_tile_ != press_tile_) hover_k_[size_t(hover_tile_)].go(1.f, th.ms(theme::T::fastMs));
        if (hover_tile_ >= 0) invalidate(tile_rect(hover_tile_));
        hover_tile_ = t;
        if (t >= 0) { hover_k_[size_t(t)].go(1.06f, th.ms(theme::T::fastMs)); invalidate(tile_rect(t)); }
    }

    void set_focus(Focus f) {
        Focus o = focus_;
        focus_ = f;
        if (o == Focus::List && f != Focus::List) { all_.focused = false; }
        invalidate(field_rect().inset(-2));
        invalidate(ring_area());
        if (f == Focus::Grid) move_ring(tile_rect(grid_cur_), theme::T::rMd);
        else if (f == Focus::Chip) move_ring(chip_rect(), 13);
        else if (f == Focus::Power) move_ring(power_rect(), theme::T::rSm);
        else ring_rect_ = Rect{};
        ime::update(this);
    }
    // TH-20: one ring that appears at once and settles from 5 % larger in 140 ms
    void move_ring(const Rect &r, float radius) {
        if (!ring_rect_.empty()) invalidate(ring_area());
        ring_rect_ = r;
        ring_r_ = radius;
        if (focus_ == Focus::Grid) { Rect c = tile_cell(grid_cur_); ring_rect_ = Rect{c.x + (kCellW - 72) / 2, c.y + 12, 72, 72}; }
        const auto &t = theme::get();
        if (t.motion > 0) ring_.go(1.f, t.ms(140), 1.05f); else ring_.set(1.f);
        invalidate(ring_area());
    }
    void paint_ring(Canvas &c) {
        if (ring_rect_.empty() || power_.visible()) return;
        if (focus_ != Focus::Grid && focus_ != Focus::Chip && focus_ != Focus::Power) return;
        if (pane() == Pane::Results && focus_ != Focus::Power) return;
        float k = ring_.value();
        Rect r = ring_rect_;
        float dw = r.w * (k - 1) / 2, dh = r.h * (k - 1) / 2;
        kit::focus_ring(c, Rect{r.x - dw, r.y - dh, r.w + 2 * dw, r.h + 2 * dh}, ring_r_);
    }

    void text_changed() {
        invalidate(field_rect().inset(-2));
        ime::update(this);
        Pane pn = pane();
        if (pn != cur_pane_) switch_pane(pn);
        if (pn == Pane::Results) refresh_results();
    }
    void switch_pane(Pane pn) {
        cur_pane_ = pn;
        const auto &t = theme::get();
        // ST-25: the incoming pane is there at once and settles; the outgoing one is gone at once
        if (t.motion > 0) pane_k_.go(1.f, t.ms(150), 0.f); else pane_k_.set(1.f);
        if (pn != Pane::Results && focus_ == Focus::List && pn != Pane::All) focus_ = Focus::Field;
        invalidate(Rect{0, 70, kW, float(h_) - 70 - 57});
        if (!ring_rect_.empty()) invalidate(ring_area());
    }
    void refresh_results() {
        kit::Prof prof_("search-start");
        std::vector<search::Row> rows;
        search::query(field_.display(), size_t(max_rows_), true, rows);
        list_.set(std::move(rows));
    }

    void chip_clicked() {
        if (all_open_) { all_open_ = false; all_.close_letters(); switch_pane(Pane::Home); if (focus_ == Focus::Chip) move_ring(chip_rect(), 13); return; }
        // ST-26: list style shows the list here; grid style opens the full-screen grid
        if (style() == "grid") { close(); popups::show("allapps"); return; }
        all_open_ = true;
        all_.reset();
        switch_pane(Pane::All);
        if (focus_ == Focus::Chip) move_ring(chip_rect(), 13);
    }

    void escape() {
        // ST-32: All apps (not searching) first closes the letter grid, then returns home
        if (!searching() && all_open_) {
            if (all_.letters_open()) { all_.close_letters(); return; }
            all_open_ = false;
            if (focus_ == Focus::List) set_focus(Focus::Field);
            switch_pane(Pane::Home);
            return;
        }
        close();
    }

    void activate_result(int i) {
        if (i < 0 || i >= list_.count()) return;
        search::Row r = list_.rows()[size_t(i)];
        close();
        search::activate(r);
    }

    void open_power() {
        // ST-30: above the button, right edge at panel right - 12, bottom at panel bottom - 52
        power_.open_at(kW - 12, float(h_) - 52, true);
        invalidate(power_rect());
    }

    void launch_pin(int i) {
        if (i < 0 || i >= pins_shown()) return;
        const apps::App *a = pins_[size_t(i)];
        close();
        apps::launch(*a);
    }

    void resolve_pins() {
        pins_.clear();
        pin_idx_.clear();
        for (int k = 0; k < kPins; k++)
            if (const apps::App *a = apps::resolve_key(kPinKeys[k], true)) { pins_.push_back(a); pin_idx_.push_back(k); }
        for (auto &b : pin_lay_ok_) b = false;
        if (grid_cur_ >= pins_shown()) grid_cur_ = 0;
    }

    void apps_changed() {
        // app pointers are new: everything that keeps one is rebuilt
        resolve_pins();
        all_.rebuild_if_changed();
        if (searching()) refresh_results();
        invalidate();
    }

    void load_user() {
        struct passwd *pw = getpwuid(getuid());
        std::string login = pw ? pw->pw_name : "";
        std::string full = pw && pw->pw_gecos ? pw->pw_gecos : "";
        full = full.substr(0, full.find(','));
        user_ = full.empty() ? login : full;
        if (user_.empty()) user_ = "?";
        std::string first(kit::utf8_first(user_));
        if (first.size() == 1) first[0] = char(toupper(uint8_t(first[0])));
        user_initial_ = first;
        const char *home = getenv("HOME");
        for (std::string f : {std::string(home ? home : "") + "/.face.icon", std::string(home ? home : "") + "/.face",
                              "/var/lib/AccountsService/icons/" + login}) {
            if (access(f.c_str(), R_OK) == 0) { face_ = f; break; }
        }
    }

    pixman_image_t *avatar(Canvas &c) {
        if (avatar_tried_) return avatar_;
        avatar_tried_ = true;
        if (face_.empty()) return nullptr;
        int px = c.px(28);
        pixman_image_t *img = icon::load_file(face_.c_str(), px, px);
        if (!img) return nullptr;
        // circle: draw a white disc, keep the photo only inside it (PreserveAspectCrop is load_file's)
        pixman_image_t *out = pixman_image_create_bits(PIXMAN_a8r8g8b8, px, px, nullptr, 0);
        Canvas cc(out, 1.f);
        cc.round(Rect{0, 0, float(px), float(px)}, px / 2.f, Color::rgb(0xFFFFFF));
        pixman_image_composite32(PIXMAN_OP_IN, img, nullptr, out, 0, 0, 0, 0, 0, 0, px, px);
        pixman_image_unref(img);
        avatar_ = out;
        return avatar_;
    }

    // ---------------------------------------------------------------- painting
    void heading(Canvas &c, const TextLayout &t, float cy, float alpha) { kit::text_mid(c, t, 28, cy, kit::pal().text1.with_alpha(alpha)); }

    void paint_chip(Canvas &c, float alpha, float dy) {
        const kit::Pal &p = kit::pal();
        bool back = all_open_ && !searching();
        Rect r = chip_rect();
        r.y += dy;
        Color fill = p.dark ? Color::white(chip_hover_ ? .18f : .12f) : Color::white(chip_hover_ ? .90f : .60f);
        c.round(r, 13, fill.with_alpha(alpha));
        const TextLayout &t = back ? chip_back_ : chip_all_;
        float cy = r.y + r.h / 2;
        if (back) {
            kit::glyph(c, "chevron-left", r.x + 11 + 6, cy, 12, p.text1.with_alpha(alpha));
            kit::text_mid(c, t, r.x + 11 + 12 + 4, cy, p.text1.with_alpha(alpha));
        } else {
            kit::text_mid(c, t, r.x + 11, cy, p.text1.with_alpha(alpha));
            kit::glyph(c, "chevron-right", r.x + 11 + t.width() + 4 + 6, cy, 12, p.text1.with_alpha(alpha));
        }
    }

    void paint_home(Canvas &c, const Rect &dirty, float alpha, float dy) {
        const kit::Pal &p = kit::pal();
        heading(c, h_pinned_, 100 + dy, alpha);
        paint_chip(c, alpha, dy);
        for (int i = 0; i < pins_shown(); i++) {
            Rect cell = tile_cell(i);
            cell.y += dy;
            if (cell.y > dirty.y + dirty.h || cell.y + cell.h < dirty.y) continue;
            Rect tile{cell.x + (kCellW - 72) / 2, cell.y + 12, 72, 72};
            if (i == press_tile_) c.round(tile, theme::T::rMd, (p.dark ? Color::white(.12f) : Color::black(.12f)).with_alpha(alpha));
            else if (i == hover_tile_) c.round(tile, theme::T::rMd, (p.dark ? Color::white(.11f) : Color::black(.08f)).with_alpha(alpha));   // G11: .08 was hard to see
            const apps::App *a = pins_[size_t(i)];
            kit::icon_scaled(c, a->icon, cell.x + kCellW / 2, cell.y + 24 + 20, 40, hover_k_[size_t(i)].value(), alpha);
            if (!pin_lay_ok_[i]) {
                pin_lay_ok_[i] = true;
                std::string label = a->own ? a->name : pin_label(pin_idx_[size_t(i)]);
                kit::set_text(pin_lay_[i], label, theme::T::fsSmall, Weight::Normal, scale(), 92);
            }
            const TextLayout &l = pin_lay_[i];
            c.text(l, cell.x + (kCellW - l.width()) / 2, cell.y + 24 + 40 + 8 + l.ascent(), p.text1.with_alpha(alpha));
        }
        // ---- recommended (ST-17..19)
        int slots = doc_slots();
        if (slots == 0) return;
        kit::text_mid(c, h_rec_, 28, 367 + h_rec_.height() / 2 + dy, p.text1.with_alpha(alpha));
        if (docs_.empty()) {
            kit::text_mid(c, rec_empty_, (kW - rec_empty_.width()) / 2, 414 + dy, p.text2.with_alpha(alpha));
            return;
        }
        if (!doc_lay_ok_) {
            doc_lay_ok_ = true;
            for (int i = 0; i < int(docs_.size()) && i < 6; i++) {
                kit::set_text_mid(doc_name_[i], docs_[size_t(i)].name, theme::T::fsBody, Weight::Normal, scale(), 293 - 10 - 32 - 12 - 8);
                kit::set_text(doc_where_[i], docs_[size_t(i)].where, theme::T::fsTiny, Weight::Normal, scale(), 293 - 10 - 32 - 12 - 8);
            }
        }
        for (int i = 0; i < int(docs_.size()) && i < slots; i++) {
            Rect r = doc_rect(i);
            r.y += dy;
            if (r.y > dirty.y + dirty.h || r.y + r.h < dirty.y) continue;
            if (i == doc_hover_) c.round(r, theme::T::rSm, p.hoverStrong.with_alpha(alpha));
            float cy = r.y + r.h / 2;
            kit::icon(c, docs_[size_t(i)].icon, r.x + 10 + 16, cy, 32, alpha);
            const TextLayout &n = doc_name_[i], &w = doc_where_[i];
            float tot = n.height() + w.height();
            c.text(n, r.x + 10 + 32 + 12, cy - tot / 2 + n.ascent(), p.text1.with_alpha(alpha));
            c.text(w, r.x + 10 + 32 + 12, cy - tot / 2 + n.height() + w.ascent(), p.text2.with_alpha(alpha));
        }
    }

    void paint_all(Canvas &c, const Rect &dirty, float alpha, float dy) {
        heading(c, h_all_, 100 + dy, alpha);
        paint_chip(c, alpha, dy);
        all_.paint(c, dirty, alpha, dy);
    }

    void paint_results(Canvas &c, const Rect &dirty, float alpha, float dy) {
        heading(c, h_best_, 100 + dy, alpha);
        (void)alpha;
        list_.paint(c, dirty);
    }

    void paint_footer(Canvas &c, const Rect &dirty) {
        const kit::Pal &p = kit::pal();
        float y = footer_y();
        if (y > dirty.y + dirty.h) return;
        Rect f{1, y + 1, kW - 2, 56 - 1};
        {   // ST-28: black 3 %, square top corners, bottom corners radius 27
            kit::ClipScope top(c, Rect{f.x, f.y, f.w, 28}, dirty);
            if (!top.empty()) c.fill(f, Color::black(.03f));
        }
        {
            kit::ClipScope bot(c, Rect{f.x, f.y + 28, f.w, f.h}, dirty);
            if (!bot.empty()) c.round(Rect{f.x, f.y - 28, f.w, f.h + 28}, 27, Color::black(.03f));
        }
        c.fill(Rect{1, y, kW - 2, 1}, p.dark ? Color::white(.06f) : Color::white(.50f));
        // user button (ST-29)
        Rect u = user_rect();
        if (user_hover_) c.round(u, theme::T::rSm, p.hoverStrong);
        float cy = u.y + u.h / 2;
        if (pixman_image_t *av = avatar(c)) c.image(av, (c.px(27 + 14) - pixman_image_get_width(av) / 2) / c.scale(), (c.px(cy) - pixman_image_get_height(av) / 2) / c.scale());
        else {
            c.round(Rect{27, cy - 14, 28, 28}, 14, Color::rgb(0x5E5E66));
            kit::text_mid(c, user_letter_, 27 + 14 - user_letter_.width() / 2, cy, Color::rgb(0xFFFFFF));
        }
        kit::text_mid(c, user_name_, 27 + 28 + 10, cy, p.text1);
        // power button (ST-30)
        Rect pw = power_rect();
        if (power_hover_ || power_.visible()) c.round(pw, theme::T::rSm, p.hoverStrong);
        kit::glyph(c, "power", pw.x + 16, pw.y + 16, 16, p.text1);
    }
};

struct Reg {
    Reg() {
        // ST-27: live change of the All-apps style (bus handlers are registered once the loop runs)
        Loop::get().defer([] { bus::on_query("start-allapps", [](std::string_view v) { if (v == "list" || v == "grid") g_style = std::string(v); }); });
    }
} g_reg;
} // namespace
DS_POPUP("start", Start);
} // namespace ds
