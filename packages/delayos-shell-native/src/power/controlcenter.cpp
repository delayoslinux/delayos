// 하는 일: 제어 센터 팝업 "controlcenter" (CC-01..45). Wi-Fi · 블루투스 · 다크 모드 · 집중 모드 타일, 전원 모드(+ 확인 카드),
//          게임 모드, 디스플레이/소리 슬라이더와 출력 장치 목록, 캡처 · 설정 · 잠금 · 전원 단추, 가상 데스크톱,
//          알림 목록(notify/list), 배터리. 값은 state.h 의 신호로만 바뀌고, 바뀐 칸만 다시 그려요.
// 부르는 곳: delay-shell toggle controlcenter (Meta+A, Meta+N), 바 상태 칸, 종.
#include "bus/bus.h"
#include "core/config.h"
#include "core/module.h"
#include "core/i18n.h"
#include "core/launch.h"
#include "core/loop.h"
#include "notify/banner.h"
#include "notify/list.h"
#include "notify/server.h"
#include "power/powermenu.h"
#include "session/kit.h"
#include "session/session.h"
#include "tray/state.h"
#include "ui/popup.h"
#include "wl/wl.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ds::s3 {
void boot();
namespace {
constexpr float kW = 344, kPad = 12, kCol = 322, kSp = 11;

struct Mode { const char *id, *name, *short_, *glyph; const char *lines[3]; };
const Mode kModes[3] = {
    {"performance", N_("Best performance"), N_("Best performance"), "activity",
     {N_("Power profile: performance (the CPU runs faster, at higher clocks)"), N_("Effects and animations as this PC's default"), N_("Uses the battery faster")}},
    {"balanced", N_("Balanced"), N_("Recommended"), "sparkle",
     {N_("Balance of performance and power use (this PC's default)"), N_("All effects and animations on"), N_("Power profile and refresh rate as before")}},
    {"saver", N_("Power saver"), N_("Longer battery"), "battery",
     {N_("Power profile: power saver, screen 60 Hz (if it runs faster now)"), N_("Blur, window effects and animations off, opaque panels"), N_("No app prelaunch: about 70 MB less standby memory")}},
};
int mode_index(const std::string &m) {   // CC-45: old names map to the new ones
    if (m == "performance") return 0;
    if (m == "saver" || m == "minimal") return 2;
    return 1;
}

enum Hot {
    H_NONE = 0, H_WIFI_C, H_WIFI_T, H_BT_C, H_BT_T, H_DARK, H_FOCUS, H_SEG0, H_SEG1, H_SEG2, H_GAME_C, H_GAME_T,
    H_BR, H_SND, H_SND_GLYPH, H_SND_TITLE, H_CAP, H_SET, H_LOCK, H_POWER, H_DESK_ADD, H_SCRIM, H_CANCEL, H_OK, H_IP,
    H_SINK = 100, H_DESK = 200,
};
enum BlockKind { B_TOP, B_NET, B_POWER, B_BRIGHT, B_SOUND, B_SINKS, B_BUTTONS, B_DESK, B_NOTES, B_BATTERY };

struct Slider {
    float local = 0;         // shown value 0..1
    bool holding = false;    // finger on it / recent input
    uint64_t last_input = 0;
    uint64_t last_send = 0;
    float sent = -1;
    int timer = -1, release = -1;
};

class ControlCenter : public Popup {
public:
    ControlCenter() : Popup([] {
        LayerSpec s;
        s.layer = LayerSpec::Top;
        s.anchor = LayerSpec::AnchorBottom | LayerSpec::AnchorRight;
        s.width = int(kW); s.height = 400;
        s.margin[1] = 12; s.margin[2] = 10;
        s.ns = "delayos-popup";
        return s;
    }()) {
        boot();
        st::start();
        auto relay = [this] { if (visible()) relayout(); else dirty_ = true; };
        conns_[0] = st::net_changed.connect([this] { if (visible()) relayout(); else dirty_ = true; });
        conns_[1] = st::bt_changed.connect([this] { if (visible()) { texts(); invalidate_block(B_TOP); } else dirty_ = true; });
        conns_[2] = st::audio_changed.connect([this, relay] { if (!snd_.holding) snd_.local = std::min(1.f, st::audio().vol); relay(); });
        conns_[3] = st::bright_changed.connect([this, relay] {
            const auto &b = st::bright();
            if (!br_.holding && b.max > 0) br_.local = float(b.val) / float(b.max);
            relay();
        });
        conns_[4] = st::bat_changed.connect(relay);
        conns_[5] = st::desk_changed.connect(relay);
        conns_[6] = notify::dnd_changed.connect([this] { if (visible()) { texts(); invalidate_block(B_TOP); } });
        conns_[7] = theme::changed.connect([this] {
            if (!visible()) { dirty_ = true; return; }
            // PS-03: a power mode set elsewhere (delay-perfmode, Settings) moves the chip while the CC is open
            const auto &pm = theme::get().perf_mode;
            bool moved = !pm.empty() && pm != seen_pm_;
            seen_pm_ = pm;
            int i = moved ? mode_index(pm) : mode_;
            if (i != mode_) { seg_from_ = float(mode_); seg_anim_.start(theme::get().ms(160)); mode_ = i; mode_name_ = kModes[i].id; texts(); }
            relayout();
        });
        list_.invalidate = [this](const Rect &r) {
            float oy = block_y(B_NOTES);
            if (oy >= 0) inval(Rect{kPad + r.x, kPad + oy - scroll_ + r.y, r.w, r.h});
        };
        list_.relayout = [this] { if (visible()) relayout(); else dirty_ = true; };
    }
    ~ControlCenter() override {
        st::net_changed.disconnect(conns_[0]); st::bt_changed.disconnect(conns_[1]); st::audio_changed.disconnect(conns_[2]);
        st::bright_changed.disconnect(conns_[3]); st::bat_changed.disconnect(conns_[4]); st::desk_changed.disconnect(conns_[5]);
        notify::dnd_changed.disconnect(conns_[6]); theme::changed.disconnect(conns_[7]);
    }

    // ------------------------------------------------------------------ open / close
    void opened() override {
        banner::hold();                     // NT-15: no banners while open, pending ones go to the list
        sinks_open_ = false;                // CC-07
        reveal_ip_ = false;                // privacy: masked again on every open (screenshots, streaming)
        pending_ = -1; card_out_ = false;
        scroll_ = 0;
        hover_ = press_ = -1;
        // placement (CC-03): above the system group / taskbar, right edges aligned
        edge_ = bar_edge();
        top_ = false;
        spec_.anchor = LayerSpec::AnchorBottom | LayerSpec::AnchorRight;
        set_exclusive(-1);
        set_margin(0, edge_.right, edge_.bottom, 0);
        mode_ = mode_index(theme::get().perf_mode.empty() ? mode_name_ : theme::get().perf_mode);
        seen_pm_ = theme::get().perf_mode;
        seg_from_ = float(mode_);
        const auto &a = st::audio();
        snd_.local = std::min(1.f, a.vol);
        const auto &b = st::bright();
        if (b.max > 0) br_.local = float(b.val) / float(b.max);
        reveal_.start(theme::get().ms(220 + 50));
        relayout(false);
        // the bell opens it at the notification list (G24/G5: on a short screen the list was below the edge)
        if (cc_take_notes_first()) {
            float oy = block_y(B_NOTES);
            // only as far as the first notifications need: the tiles at the top stay in view when they fit (global
            // retest 3 Q1: it opened at the very bottom and Ethernet / Bluetooth / Dark mode were cut off)
            float need = oy + kPad + std::min(240.f, list_.height() + 40) - float(h_);
            if (oy >= 0 && need > 0) { scroll_ = std::max(0.f, std::min({need, oy - 40, content_h_ + 2 * kPad - float(h_)})); invalidate(); }
        }
        // CC-06: 60 ms after open, ask for the live state; the last known one shows meanwhile
        Loop::get().after(60, [this] {
            if (!visible()) return;
            st::refresh_net();
            read_cmd({"/usr/local/bin/delay-perfmode", "get"}, [this](int, std::string out) {
                std::string m = out.substr(0, out.find('\n'));
                int i = mode_index(m);
                mode_name_ = kModes[i].id;
                if (i != mode_) { seg_from_ = float(mode_); seg_anim_.start(theme::get().ms(160)); mode_ = i; texts(); invalidate_block(B_POWER); }
            });
            game_refresh();
        });
    }
    void about_to_hide() override {
        cc_set_opener(nullptr, false);   // opened next time by a shortcut: no stale button lit (G24)
        power_menu_close();
        close_on_focus_loss = true;
        list_.reset_anim();
    }

    // ------------------------------------------------------------------ layout
    struct Block { BlockKind k; float y, h; int reveal; };
    std::vector<Block> blocks_;
    struct HotR { Rect r; int id; };
    std::vector<HotR> hots_;
    float content_h_ = 0, scroll_ = 0;
    bool dirty_ = true, top_ = false;
    BarEdge edge_ = bar_edge();

    float block_y(BlockKind k) const { for (auto &b : blocks_) if (b.k == k) return b.y; return -1; }
    // taller than the screen: blocks scroll and are clipped to the inner edge, which needs the whole
    // surface redrawn (the clip replaces the frame's damage clip); otherwise only the rect
    bool scrolls() const { return content_h_ + 2 * kPad > float(h_) + .5f; }
    void inval(const Rect &r) { if (scrolls()) invalidate(); else invalidate(r); }
    void invalidate_block(BlockKind k) {
        for (auto &b : blocks_) if (b.k == k) inval(Rect{0, kPad + b.y - scroll_ - 10, kW, b.h + 20});
    }

    float screen_h() const {
        auto &o = Wl::get().outputs;
        if (o.empty() || !o[0]->height) return 1080;
        // the output's logical height (xdg-output): before the first map scale() is still 1, so at 150 % the panel
        // was allowed 1200 px on an 800 px screen, ran off the bottom and never scrolled (final ISO test G5/G6)
        Output *on = output() ? output() : o[0];
        if (on->lh > 0) return float(on->lh);
        float s = scale() > 0 ? scale() : 1;
        int dev = (o[0]->transform & 1) ? o[0]->width : o[0]->height;
        return float(dev) / s;
    }

    void relayout(bool keep_scroll = true) {
        dirty_ = false;
        blocks_.clear();
        float y = 0;
        auto add = [&](BlockKind k, float h, int rv) { blocks_.push_back({k, y, h, rv}); y += h + kSp; };
        add(B_TOP, 150, 0);
        { const auto &n = st::net(); if (n.connected && !n.name.empty()) add(B_NET, 44, 0); }
        add(B_POWER, 126, 1);
        if (st::bright().avail) add(B_BRIGHT, 75, 2);
        if (st::audio().sink) add(B_SOUND, 75, 2);
        if (st::audio().sinks.size() > 1 && sinks_open_) add(B_SINKS, 34.f * float(st::audio().sinks.size()), 3);
        add(B_BUTTONS, 69, 4);
        add(B_DESK, 57, 5);
        float lh = list_.build(scale());
        if (lh > 0) add(B_NOTES, lh, 5);
        if (st::bat().present) add(B_BATTERY, 50, 5);
        content_h_ = y - kSp;
        float maxh = screen_h() - float(edge_.bottom) - 12;
        float h = std::min(maxh, content_h_ + 2 * kPad);
        if (!keep_scroll) scroll_ = 0;
        scroll_ = std::max(0.f, std::min(scroll_, content_h_ + 2 * kPad - h));
        texts();
        hots();
        if (int(h + .5f) != h_) set_size(int(kW), int(h + .5f));
        invalidate();
    }

    // ------------------------------------------------------------------ text
    TextLayout wifi_t_, wifi_s_, bt_t_, bt_s_, dark_t_, dark_s_, foc_t_, foc_s_;
    TextLayout pm_t_, pm_short_, seg_[3], game_t_, game_s_;
    float seg_x_[4] = {0, 102, 204, 306};   // segment edges in the 306 px track: widths follow the labels (G23)
    TextLayout net_t_, ip_t_;
    bool reveal_ip_ = false;          // IP addresses stay masked until clicked; masked again on every open
    static std::string mask_ip(const std::string &ip) {
        std::string m;
        for (char ch : ip) m += (ch == '.' || ch == ':') ? std::string(1, ch) : std::string("\u2022");
        return m;
    }
    TextLayout br_t_, br_v_, snd_t_, snd_v_;
    std::vector<TextLayout> sink_t_;
    TextLayout btn_[4], desk_t_, bat_t_, bat_v_;
    std::vector<TextLayout> chips_;
    TextLayout card_title_, card_sub_, card_cancel_, card_ok_;
    std::vector<TextLayout> card_tl_, card_sl_;   // title / subtitle, up to 2 lines each (the title was cut, global retest M11)
    float card_head_ = 36;
    std::vector<std::vector<TextLayout>> card_lines_;

    void texts() {
        float s = scale();
        const auto &n = st::net();
        const auto &b = st::bt();
        bool dark = theme::get().dark;
        auto row = [s](TextLayout &t, TextLayout &st_, const std::string &a, const std::string &b, float w) {
            t.set(a, 13, Weight::SemiBold, s, w);
            st_.set(b, 11, Weight::Normal, s, w);
        };
        // CC-12/13
        std::string ws;
        if (n.wired) ws = !n.wifi_hw ? _("Connected") : n.wifi_on ? _("Connected · Wi-Fi on") : _("Connected · Wi-Fi off");
        else if (!n.wifi_hw) ws = _("Unavailable");
        else if (!n.wifi_on) ws = _("Off");
        else if (n.connected && !n.name.empty()) ws = n.name;
        else ws = _("Not connected");
        row(wifi_t_, wifi_s_, n.wired ? _("Ethernet") : "Wi-Fi", ws, 155 - 55 - 8);
        {
            std::string nt = n.name;
            if (n.mbps) { char sp[32]; snprintf(sp, sizeof sp, " \u00b7 %u Mb/s", n.mbps); nt += sp; }
            const std::string &ip = n.ip4.empty() ? n.ip6 : n.ip4;
            ip_t_.set(ip.empty() ? std::string() : reveal_ip_ ? ip : mask_ip(ip), 12, Weight::Normal, s, 170);
            float nw = kCol - 34 - 12 - (ip_t_.width() > 0 ? ip_t_.width() + 24 : 0);
            net_t_.set(nt, 12, Weight::Normal, s);
            // the name first: the link speed only when both fit ("Wired connection 1 · 10000 …" was cut; G23)
            if (net_t_.width() > nw) net_t_.set(n.name, 12, Weight::Normal, s, nw);
            else net_t_.set(nt, 12, Weight::Normal, s, nw);
        }
        row(bt_t_, bt_s_, _("Bluetooth"), !b.available ? _("Unavailable") : b.on ? _("On") : _("Off"), 155 - 55 - 8);
        row(dark_t_, dark_s_, _("Dark mode"), dark ? _("On") : _("Off"), 155 - 55 - 8);
        row(foc_t_, foc_s_, _("Focus"), notify::dnd() ? _("Do not disturb") : _("Off"), 155 - 55 - 8);
        pm_t_.set(_("Power mode"), 13, Weight::SemiBold, s);
        pm_short_.set(_(kModes[mode_].short_), 12, Weight::Normal, s, 160);
        // one size for all three labels, each segment as wide as its label + 16 and the rest shared out: equal
        // thirds drew "Best performance" smaller than the other two (global retest G23). Smaller only when the
        // three together do not fit; a label still too wide is cut.
        float need = 0, seg_sz = 12;
        for (; seg_sz >= 9; seg_sz -= 1) {
            need = 0;
            for (int i = 0; i < 3; i++) { seg_[i].set(_(kModes[i].name), seg_sz, Weight::SemiBold, s); need += seg_[i].width() + 16; }
            if (need <= 306 || seg_sz <= 9) break;
        }
        float extra = std::max(0.f, (306 - need) / 3), x = 0;
        for (int i = 0; i < 3; i++) {
            float w = need <= 306 ? seg_[i].width() + 16 + extra : 306 / 3.f;
            if (seg_[i].width() > w - 8) seg_[i].set(_(kModes[i].name), seg_sz, Weight::SemiBold, s, w - 8);
            seg_x_[i] = x;
            x += w;
        }
        seg_x_[3] = 306;
        row(game_t_, game_s_, _("Game mode"), game_on_ ? _("On · Win+G") : _("Off · Win+G"), 300 - 44 - 8);
        char v[32];
        br_t_.set(_("Display"), 13, Weight::SemiBold, s);
        snprintf(v, sizeof v, "%d%%", int(std::lround(br_.local * 100)));
        br_v_.set(v, 12, Weight::Normal, s);
        snd_t_.set(_("Sound"), 13, Weight::SemiBold, s);
        const auto &a = st::audio();
        if (a.muted) snd_v_.set(_("Mute"), 12, Weight::Normal, s);
        else { snprintf(v, sizeof v, "%d%%", int(std::lround(snd_.local * 100))); snd_v_.set(v, 12, Weight::Normal, s); }
        sink_t_.resize(a.sinks.size());
        for (size_t i = 0; i < a.sinks.size(); i++) sink_t_[i].set(a.sinks[i].desc, 12, Weight::Normal, s, kCol - 34 - 10);
        const char *bl[4] = {N_("Snip"), N_("Settings"), N_("Lock"), N_("Power")};
        for (int i = 0; i < 4; i++) btn_[i].set(_(bl[i]), 12, Weight::Normal, s, 70);
        desk_t_.set(tr_ctx("cc\004Desktop", "Desktop"), 13, Weight::SemiBold, s);
        const auto &d = st::desktops();
        chips_.resize(d.list.size());
        for (size_t i = 0; i < d.list.size(); i++) { snprintf(v, sizeof v, "%zu", i + 1); chips_[i].set(v, 12, Weight::SemiBold, s); }
        const auto &bt = st::bat();
        bat_t_.set(_("Battery"), 13, Weight::SemiBold, s);
        const char *bs = bt.state == 1 ? _("Charging") : bt.state == 4 ? _("Fully charged") : (bt.ac && bt.state != 2) ? _("Not charging") : _("On battery");
        snprintf(v, sizeof v, "%d%%  ·  ", bt.pct);
        bat_v_.set(std::string(v) + bs, 12, Weight::Normal, s);
        if (pending_ >= 0) card_texts();
    }

    // ------------------------------------------------------------------ hot areas (content coordinates)
    void hots() {
        hots_.clear();
        auto add = [this](Rect r, int id) { hots_.push_back({r, id}); };
        for (auto &b : blocks_) {
            float y = b.y;
            switch (b.k) {
            case B_TOP:
                add({11, y + 27, 34, 34}, H_WIFI_C); add({55, y + 27, 100, 34}, H_WIFI_T);
                add({11, y + 89, 34, 34}, H_BT_C); add({55, y + 89, 100, 34}, H_BT_T);
                add({167, y, 155, 70}, H_DARK); add({167, y + 80, 155, 70}, H_FOCUS);
                break;
            case B_NET:
                if (ip_t_.width() > 0) add({kCol - 12 - ip_t_.width() - 6, y + 8, ip_t_.width() + 12, 28}, H_IP);
                break;
            case B_POWER:
                for (int i = 0; i < 3; i++) add({8 + seg_x_[i], y + 38, seg_x_[i + 1] - seg_x_[i], 36}, H_SEG0 + i);
                add({11, y + 84, 34, 34}, H_GAME_C); add({55, y + 84, 256, 34}, H_GAME_T);
                break;
            case B_BRIGHT: add({11, y + 37, 300, 28}, H_BR); break;
            case B_SOUND:
                add({11, y + 37, 28, 28}, H_SND_GLYPH); add({39, y + 37, 272, 28}, H_SND);
                if (st::audio().sinks.size() > 1) add({0, y, kCol, 32}, H_SND_TITLE);
                break;
            case B_SINKS:
                for (size_t i = 0; i < st::audio().sinks.size(); i++) add({0, y + 34.f * i, kCol, 34}, H_SINK + int(i));
                break;
            case B_BUTTONS:
                for (int i = 0; i < 4; i++) add({83.f * i, y, 72, 69}, H_CAP + i);
                break;
            case B_DESK: {
                const auto &d = st::desktops();
                float x = kCol - 10 - 26;
                add({x, y + (57 - 26) / 2, 26, 26}, H_DESK_ADD);
                if (d.list.size() > 1)
                    for (size_t i = d.list.size(); i-- > 0;) { x -= 6 + 30; add({x, y + (57 - 26) / 2, 30, 26}, H_DESK + int(i)); }
                break;
            }
            default: break;
            }
        }
    }
    int hot_at(float x, float y) const {   // surface coordinates
        if (pending_ >= 0) {
            if (card_btn_[0].contains(x, y)) return H_CANCEL;
            if (card_btn_[1].contains(x, y)) return H_OK;
            if (card_.contains(x, y)) return H_NONE;
            return H_SCRIM;
        }
        float cx = x - kPad, cy = y - kPad + scroll_;
        for (auto &h : hots_) if (h.r.contains(cx, cy)) return h.id;
        return H_NONE;
    }
    Rect hot_rect(int id) const {
        if (id == H_CANCEL) return card_btn_[0];
        if (id == H_OK) return card_btn_[1];
        for (auto &h : hots_) if (h.id == id) return {h.r.x + kPad - 4, h.r.y + kPad - scroll_ - 4, h.r.w + 8, h.r.h + 8};
        return {};
    }

    // ------------------------------------------------------------------ paint
    float lift(int n) const {
        if (!reveal_.ms) return 0;
        float t = (reveal_.t() * (220.f + 50) - n * 22.f) / 220.f;   // each tile 0.1 later (CC-05)
        return 8 * (1 - theme::ease_out(t));
    }
    void tile(Canvas &c, Rect r, bool hv) {
        c.round(r, theme::T::rLg, glass_tile());
        if (hv) c.round(r, theme::T::rLg, hover());
    }
    void toggle(Canvas &c, float x, float y, const char *g, bool on, bool enabled, bool pressed) {
        const auto &t = theme::get();
        float a = enabled ? 1 : .6f;
        float d = pressed ? 34 * .9f : 34;
        Rect r{x + (34 - d) / 2, y + (34 - d) / 2, d, d};
        c.round(r, d / 2, (on ? t.accent : (t.dark ? Color::white(.14f) : Color::rgb(0xD7D7DC))).with_alpha(a));
        glyph(c, g, r, 16, (on ? text_on_accent() : text1()).with_alpha(a));
    }
    void trow(Canvas &c, float x, float y, const TextLayout &t, const TextLayout &s) {
        float th = t.height() + s.height();
        float ty = y + (34 - th) / 2;
        c.text(t, x, ty + t.ascent(), text1());
        c.text(s, x, ty + t.height() + s.ascent(), text2());
    }
    void slider(Canvas &c, float ox, float y, const TextLayout &title, const TextLayout &val, float v, const char *g, bool pressed) {
        const auto &t = theme::get();
        tile(c, {ox, y, kCol, 75}, false);
        c.text(title, ox + 12, y + 12 + title.ascent(), text1());
        c.text(val, ox + kCol - 12 - val.width(), y + 13 + val.ascent(), text2());
        Rect tr{ox + 11, y + 37, 300, 28};
        // the filled part stands out from the track in both modes: lighter on dark, darker on light (the light
        // track was the darker one and the level read inverted; global retest M20)
        c.round(tr, 14, t.dark ? Color::white(.10f) : Color::rgb(0xE6E6EA));
        float fw = std::max(28.f, 300 * std::max(0.f, std::min(1.f, v)));
        c.round({tr.x, tr.y, fw, 28}, 14, t.dark ? Color::rgb(0xE4E4E8) : Color::rgb(0xB4B4BC));
        glyph(c, g, {tr.x + 7, tr.y, 14, 28}, 14, Color::rgb(0x3C3C41));
        if (pressed) {   // CC-27 value bubble
            char b[8];
            snprintf(b, sizeof b, "%d", int(std::lround(v * 100)));
            bubble_.set(b, 12, Weight::SemiBold, scale());
            float bw = std::max(38.f, bubble_.width() + 16);
            float bx = std::max(tr.x, std::min(tr.x + fw - bw / 2, tr.x + tr.w - bw));
            Rect br{bx, tr.y - 6 - 22, bw, 22};
            c.round(br, 11, t.dark ? Color::rgb(0xE4E4E8) : Color::rgb(0x2D2D31));
            c.text(bubble_, br.x + (bw - bubble_.width()) / 2, baseline_mid(bubble_, br.y, 22), t.dark ? Color::rgb(0x14161C) : Color::rgb(0xF7F7F8));
        }
    }
    TextLayout bubble_;

    void paint(Canvas &c, const Rect &dirty) override {
        const auto &t = theme::get();
        surface_bg(c, float(w_), float(h_), theme::T::rXl, glass_dark(), rim(), true);
        float ox = kPad;
        // scrolling: cut content at the inner edge, never under the rim or rounded corners
        bool sc = scrolls();
        pixman_region32_t inner;
        if (sc) {
            float s = scale();
            pixman_region32_init_rect(&inner, 0, int(kPad / 2 * s), uint32_t(std::lround(w_ * s)), uint32_t(std::max(0L, std::lround((h_ - kPad) * s))));
            c.clip(&inner);
        }
        for (auto &b : blocks_) {
            float y = kPad + b.y - scroll_ + lift(b.reveal);
            if (y > dirty.y + dirty.h || y + b.h < dirty.y) continue;
            if (y + b.h < 0 || y > h_) continue;
            switch (b.k) {
            case B_TOP: {
                const auto &n = st::net();
                const auto &bt = st::bt();
                tile(c, {ox, y, 155, 150}, false);
                bool wlit = n.wifi_on || n.wired;
                toggle(c, ox + 11, y + 27, n.wired ? "ethernet" : (n.wifi_on ? "wifi" : "wifi-off"), wlit, n.wifi_hw, press_ == H_WIFI_C);
                trow(c, ox + 55, y + 27, wifi_t_, wifi_s_);
                toggle(c, ox + 11, y + 89, bt.on ? "bluetooth" : "bluetooth-off", bt.on, bt.available, press_ == H_BT_C);
                trow(c, ox + 55, y + 89, bt_t_, bt_s_);
                tile(c, {ox + 167, y, 155, 70}, hover_ == H_DARK);
                toggle(c, ox + 167 + 11, y + 18, "contrast", t.dark, true, press_ == H_DARK);
                trow(c, ox + 167 + 55, y + 18, dark_t_, dark_s_);
                tile(c, {ox + 167, y + 80, 155, 70}, hover_ == H_FOCUS);
                bool dnd = notify::dnd();
                toggle(c, ox + 167 + 11, y + 98, dnd ? "bell-filled" : "bell", dnd, true, press_ == H_FOCUS);
                trow(c, ox + 167 + 55, y + 98, foc_t_, foc_s_);
                break;
            }
            case B_NET: {
                // name · speed, and the IP on the right: masked dots until clicked (privacy)
                const auto &n = st::net();
                tile(c, {ox, y, kCol, 44}, false);
                glyph(c, n.wired ? "ethernet" : "wifi", Rect{ox + 12, y, 14, 44}, 14, text2());
                c.text(net_t_, ox + 34, baseline_mid(net_t_, y, 44), text1());
                if (ip_t_.width() > 0) {
                    Rect ir{ox + kCol - 12 - ip_t_.width() - 6, y + 8, ip_t_.width() + 12, 28};
                    if (hover_ == H_IP) c.round(ir, theme::T::rSm, hover_strong());
                    c.text(ip_t_, ir.x + 6, baseline_mid(ip_t_, ir.y, ir.h), text2());
                }
                break;
            }
            case B_POWER: {
                tile(c, {ox, y, kCol, 126}, false);
                c.text(pm_t_, ox + 12, y + 11 + pm_t_.ascent(), text1());
                c.text(pm_short_, ox + kCol - 12 - pm_short_.width(), y + 12 + pm_short_.ascent(), text2());
                Rect tr{ox + 8, y + 38, 306, 36};
                c.round(tr, 18, t.dark ? Color::white(.06f) : Color::black(.05f));
                // segment i spans seg_x_[i]..seg_x_[i+1]; the sliding highlight interpolates both edges (G23)
                auto ex = [this](float f) {
                    int a = std::clamp(int(std::floor(f)), 0, 3);
                    int b = std::min(3, a + 1);
                    return seg_x_[a] + (seg_x_[b] - seg_x_[a]) * (f - float(a));
                };
                float p = seg_anim_.ms ? theme::ease_out(seg_anim_.t()) : 1;
                float sx = seg_from_ + (float(mode_) - seg_from_) * p;
                for (int i = 0; i < 3; i++)
                    if (hover_ == H_SEG0 + i && i != mode_)
                        c.round({tr.x + seg_x_[i] + 2, tr.y + 2, seg_x_[i + 1] - seg_x_[i] - 4, 32}, 16, hover());
                c.round({tr.x + ex(sx) + 2, tr.y + 2, ex(sx + 1) - ex(sx) - 4, 32}, 16, t.accent);
                for (int i = 0; i < 3; i++) {
                    Color fc = i == mode_ ? text_on_accent() : text1();
                    float sw = seg_x_[i + 1] - seg_x_[i];
                    c.text(seg_[i], tr.x + seg_x_[i] + (sw - seg_[i].width()) / 2, baseline_mid(seg_[i], tr.y, 36), fc);
                }
                toggle(c, ox + 11, y + 84, "gamepad", game_on_, true, press_ == H_GAME_C);
                trow(c, ox + 55, y + 84, game_t_, game_s_);
                break;
            }
            case B_BRIGHT:
                slider(c, ox, y, br_t_, br_v_, br_.local, "sun", press_ == H_BR);
                break;
            case B_SOUND: {
                const auto &a = st::audio();
                bool x = !a.sink || a.muted || snd_.local <= 0;
                slider(c, ox, y, snd_t_, snd_v_, a.muted ? 0 : snd_.local, x ? "volume-x" : "volume", press_ == H_SND);
                if (a.sinks.size() > 1) glyph(c, sinks_open_ ? "chevron-up" : "chevron-down", {ox + 12 + snd_t_.width() + 4, y + 10, 14, 18}, 12, text2());
                break;
            }
            case B_SINKS: {
                const auto &a = st::audio();
                for (size_t i = 0; i < a.sinks.size(); i++) {
                    Rect r{ox, y + 34.f * i, kCol, 34};
                    if (hover_ == H_SINK + int(i)) c.round(r, theme::T::rSm, hover_strong());
                    bool def = a.sinks[i].name == a.def;
                    glyph(c, "speaker", {r.x + 10, r.y, 14, 34}, 14, def ? t.accent : text2());
                    c.text(sink_t_[i], r.x + 34, baseline_mid(sink_t_[i], r.y, 34), text1());
                }
                break;
            }
            case B_BUTTONS: {
                const char *g[4] = {"scan", "settings", "lock", "power"};
                for (int i = 0; i < 4; i++) {
                    float d = press_ == H_CAP + i ? .94f : 1;
                    Rect r{ox + 83.f * i + 72 * (1 - d) / 2, y + 69 * (1 - d) / 2, 72 * d, 69 * d};
                    tile(c, r, hover_ == H_CAP + i);
                    glyph(c, g[i], {ox + 83.f * i, y + 15, 72, 18}, 18, text1());
                    c.text(btn_[i], ox + 83.f * i + (72 - btn_[i].width()) / 2, y + 43 + btn_[i].ascent(), text1());
                }
                break;
            }
            case B_DESK: {
                tile(c, {ox, y, kCol, 57}, false);
                c.text(desk_t_, ox + 12, baseline_mid(desk_t_, y, 57), text1());
                const auto &d = st::desktops();
                float x = ox + kCol - 10 - 26;
                Rect add{x, y + (57 - 26) / 2, 26, 26};
                if (hover_ == H_DESK_ADD) c.round(add, theme::T::rSm, hover_strong());
                glyph(c, "plus", add, 16, text2());
                if (d.list.size() > 1)
                    for (size_t i = d.list.size(); i-- > 0;) {
                        x -= 6 + 30;
                        Rect r{x, y + (57 - 26) / 2, 30, 26};
                        bool cur = d.list[i].id == d.current;
                        Color bg = cur ? t.accent : hover_ == H_DESK + int(i) ? pressed() : button_bg();
                        c.round(r, theme::T::rSm, bg);
                        c.text(chips_[i], r.x + (30 - chips_[i].width()) / 2, baseline_mid(chips_[i], r.y, 26), cur ? text_on_accent() : text1());
                    }
                break;
            }
            case B_NOTES:
                list_.paint(c, ox, y, dirty);
                break;
            case B_BATTERY: {
                const auto &bt = st::bat();
                tile(c, {ox, y, kCol, 50}, false);
                glyph(c, bt.state == 1 ? "battery-charging" : "battery", {ox + 12, y, 16, 50}, 16, text1());
                c.text(bat_t_, ox + 36, baseline_mid(bat_t_, y, 50), text1());
                c.text(bat_v_, ox + kCol - 12 - bat_v_.width(), baseline_mid(bat_v_, y, 50), text2());
                break;
            }
            }
        }
        if (sc) {
            c.clip(nullptr); pixman_region32_fini(&inner);   // whole surface is damaged while scrolling
            // a thin bar at the right edge: there is more below (G5: the notification list looked cut off)
            float track = float(h_) - 2 * kPad, total = content_h_ + 2 * kPad;
            float bh = std::max(24.f, track * float(h_) / total);
            float by = kPad + (track - bh) * scroll_ / std::max(1.f, total - float(h_));
            c.round(Rect{float(w_) - 6, by, 3, bh}, 1.5f, (theme::get().dark ? Color::white(.28f) : Color::black(.25f)));
        }
        if (pending_ >= 0 || card_out_) paint_card(c);
    }

    // ------------------------------------------------------------------ confirmation card (CC-40..44)
    int pending_ = -1;
    bool card_out_ = false;
    Anim card_in_, card_anim_out_;
    Rect card_, card_btn_[2];
    void card_texts() {
        float s = scale();
        const Mode &m = kModes[pending_];
        char b[128];
        snprintf(b, sizeof b, _("Switch to %s mode?"), _(m.name));
        wrap(card_tl_, b, 15, Weight::SemiBold, s, kW - 24 - 32 - 36 - 12, 2);
        wrap(card_sl_, _("Applies right away · you can switch back anytime"), 11, Weight::Normal, s, kW - 24 - 32 - 36 - 12, 2);
        float hh = 0;
        for (auto &x : card_tl_) hh += x.height();
        for (auto &x : card_sl_) hh += x.height();
        card_head_ = std::max(36.f, hh + 2);
        card_lines_.assign(3, {});
        for (int i = 0; i < 3; i++) wrap(card_lines_[size_t(i)], _(m.lines[i]), 12, Weight::Normal, s, kW - 24 - 32 - 13, 3);
        card_cancel_.set(_("Cancel"), 13, Weight::SemiBold, s);
        card_ok_.set(_("Switch"), 13, Weight::SemiBold, s);
        // geometry: bottom of the panel, 12 px margins
        float ch = 16 + card_head_ + 12;
        for (auto &l : card_lines_) for (auto &x : l) ch += x.height() + 2;
        ch += 6 * 3 + 12 + 32 + 16;
        card_ = {12, h_ - 12 - ch, kW - 24, ch};
        float bw0 = std::max(76.f, card_cancel_.width() + 28), bw1 = std::max(76.f, card_ok_.width() + 28);
        card_btn_[1] = {card_.x + card_.w - 16 - bw1, card_.y + card_.h - 16 - 32, bw1, 32};
        card_btn_[0] = {card_btn_[1].x - 8 - bw0, card_btn_[1].y, bw0, 32};
    }
    void ask(int m) {
        if (m == mode_) return;   // CC-21
        pending_ = m;
        card_out_ = false;
        card_texts();
        card_in_.start(theme::get().ms(200));
        invalidate();
    }
    void dismiss_card() {
        if (pending_ < 0) return;
        int ms = theme::get().ms(120);
        if (ms > 0) { card_out_ = true; card_anim_out_.start(ms); }
        out_mode_ = pending_;
        pending_ = -1;
        invalidate();
    }
    int out_mode_ = -1;
    void confirm() {
        int m = pending_;
        dismiss_card();
        if (m < 0 || m == mode_) return;
        seg_from_ = float(mode_);
        seg_anim_.start(theme::get().ms(160));
        mode_ = m;
        mode_name_ = kModes[m].id;
        texts();
        launch::run({"/usr/local/bin/delay-perfmode", "set", kModes[m].id});   // CC-43
        invalidate_block(B_POWER);
    }
    void paint_card(Canvas &c) {
        const auto &t = theme::get();
        float in = 1, y_off = 0, sa = 1, ca = 1;
        if (card_out_) {
            float p = card_anim_out_.t();
            if (p >= 1) { card_out_ = false; return; }
            sa = ca = 1 - p; y_off = 10 * p;
        } else if (card_in_.ms) {
            in = card_in_.t();
            sa = .4f + .6f * theme::ease_out(in);
            ca = .6f + .4f * theme::ease_out(in);
            y_off = 14 * (1 - ease_out_back(in, 1.2f));
        }
        c.round({0, 0, float(w_), float(h_)}, 28, (t.dark ? Color::black(.45f) : Color::black(.22f)).with_alpha(sa));
        Rect r{card_.x, card_.y + y_off, card_.w, card_.h};
        c.round(r, theme::T::rLg, (t.dark ? Color::rgb(0x1B1E27) : Color::rgb(0xFFFFFF)).with_alpha(ca));
        c.border(r, theme::T::rLg, 1, rim().with_alpha(ca));
        int mi = pending_ >= 0 ? pending_ : out_mode_;
        if (mi < 0) return;
        Rect circ{r.x + 16, r.y + 16, 36, 36};
        c.round(circ, 18, t.accent.with_alpha(ca));
        glyph(c, kModes[mi].glyph, circ, 17, text_on_accent().with_alpha(ca));
        float tx = r.x + 16 + 36 + 12;
        float th = 2;
        for (auto &l : card_tl_) th += l.height();
        for (auto &l : card_sl_) th += l.height();
        float ty = r.y + 16 + (card_head_ - th) / 2;
        for (auto &l : card_tl_) { c.text(l, tx, ty + l.ascent(), text1().with_alpha(ca)); ty += l.height(); }
        ty += 2;
        for (auto &l : card_sl_) { c.text(l, tx, ty + l.ascent(), text2().with_alpha(ca)); ty += l.height(); }
        float y = r.y + 16 + card_head_ + 12;
        for (auto &ls : card_lines_) {
            float ly = y;
            c.round({r.x + 16, ly + 6, 5, 5}, 2.5f, accent_text().with_alpha(ca));
            for (auto &l : ls) { c.text(l, r.x + 16 + 13, y + l.ascent(), text1().with_alpha(ca)); y += l.height() + 2; }
            y += 6;
        }
        Rect b0{card_btn_[0].x, card_btn_[0].y + y_off, card_btn_[0].w, 32}, b1{card_btn_[1].x, card_btn_[1].y + y_off, card_btn_[1].w, 32};
        auto sc = [](Rect r, bool p) { if (!p) return r; float k = .95f; return Rect{r.x + r.w * (1 - k) / 2, r.y + r.h * (1 - k) / 2, r.w * k, r.h * k}; };
        b0 = sc(b0, press_ == H_CANCEL); b1 = sc(b1, press_ == H_OK);
        c.round(b0, 16, button_bg().with_alpha(ca));
        if (hover_ == H_CANCEL) c.round(b0, 16, hover().with_alpha(ca));
        c.text(card_cancel_, b0.x + (b0.w - card_cancel_.width()) / 2, baseline_mid(card_cancel_, b0.y, b0.h), text1().with_alpha(ca));
        c.round(b1, 16, t.accent.with_alpha(ca * (hover_ == H_OK ? .88f : 1)));
        c.text(card_ok_, b1.x + (b1.w - card_ok_.width()) / 2, baseline_mid(card_ok_, b1.y, b1.h), text_on_accent().with_alpha(ca));
    }

    // ------------------------------------------------------------------ motion
    Anim reveal_, seg_anim_;
    float seg_from_ = 1;
    bool animating() override {
        bool full = reveal_.running() || card_in_.running() || card_out_;
        if (full) return true;
        if (seg_anim_.running()) invalidate_block(B_POWER);
        if (list_.animating()) {}
        return false;
    }

    // ------------------------------------------------------------------ input
    NoteList list_;
    int hover_ = -1, press_ = -1;
    bool sinks_open_ = false, game_on_ = false;
    int mode_ = 1;
    std::string seen_pm_;   // PS-03: the theme power mode last acted on (only a change moves the chip)
    std::string mode_name_ = "balanced";
    Slider br_, snd_;
    int drag_slider_ = 0;   // H_BR / H_SND while dragging
    int conns_[8];

    // the scroll bar at the right edge can be dragged or clicked (global retest 3 Q1: only the wheel scrolled)
    bool drag_bar_ = false;
    bool on_bar(float x) const { return scrolls() && x >= float(w_) - 14; }
    void bar_to(float y) {
        float track = float(h_) - 2 * kPad, total = content_h_ + 2 * kPad;
        float bh = std::max(24.f, track * float(h_) / total), maxs = total - float(h_);
        if (maxs <= 0 || track <= bh) return;
        float ns = std::max(0.f, std::min(maxs, (y - kPad - bh / 2) / (track - bh) * maxs));
        if (ns != scroll_) { scroll_ = ns; invalidate(); }
    }
    bool in_list(float x, float y, float &lx, float &ly) const {
        float oy = block_y(B_NOTES);
        if (oy < 0) return false;
        lx = x - kPad; ly = y - kPad + scroll_ - oy;
        return ly >= 0 && ly < list_.height() && lx >= -2 && lx < kCol + 2;
    }
    void set_hover(int h) {
        if (h == hover_) return;
        hand_cursor(h > 0 && h != H_SCRIM);
        if (hover_ > 0) inval(hot_rect(hover_));
        hover_ = h;
        if (h > 0) inval(hot_rect(h));
    }
    void pointer_motion(float x, float y) override {
        if (drag_slider_) { slide_to(drag_slider_, x); return; }
        if (drag_bar_) { bar_to(y); return; }
        float lx, ly;
        if (pending_ < 0 && in_list(x, y, lx, ly)) { set_hover(-1); list_.motion(lx, ly); return; }
        list_.leave();
        set_hover(hot_at(x, y));
    }
    void pointer_leave() override {
        set_hover(-1);
        list_.leave();
        hand_cursor(false);
        if (!drag_slider_ && press_ > 0) { int p = press_; press_ = -1; inval(hot_rect(p)); }
    }
    void pointer_axis(float, float dy) override {
        if (pending_ >= 0 || dy == 0) return;
        // wheel over a slider: ±5 % a notch (CC-26)
        if (hover_ == H_BR || hover_ == H_SND || hover_ == H_SND_GLYPH) {
            Slider &s = hover_ == H_BR ? br_ : snd_;
            float step = dy / 10.f * .05f;    // 10 units = one notch; touchpads proportionally
            set_slider(hover_ == H_BR ? H_BR : H_SND, std::max(0.f, std::min(1.f, s.local - step)));
            return;
        }
        float maxs = content_h_ + 2 * kPad - h_;
        if (maxs <= 0) return;
        float ns = std::max(0.f, std::min(maxs, scroll_ + dy * 2));   // no overscroll
        if (ns != scroll_) { scroll_ = ns; invalidate(); }
    }
    void pointer_button(uint32_t button, bool pressed, float x, float y) override {
        if (button != BTN_LEFT && button != BTN_MIDDLE) return;
        float lx, ly;
        if (button == BTN_LEFT && pending_ < 0 && (drag_bar_ || (pressed && on_bar(x)))) { drag_bar_ = pressed; if (pressed) bar_to(y); return; }
        if (pending_ < 0 && in_list(x, y, lx, ly) && button == BTN_LEFT) { list_.button(pressed, lx, ly); return; }
        int h = hot_at(x, y);
        if (pressed) {
            press_ = h;
            if (h > 0) inval(hot_rect(h));
            if (h == H_BR || h == H_SND) { drag_slider_ = h; slide_to(h, x); }
            return;
        }
        int p = press_;
        press_ = -1;
        if (p > 0) inval(hot_rect(p));
        if (drag_slider_) { drag_slider_ = 0; finish_slider(p); return; }
        if (p != h || h <= 0) return;
        if (button == BTN_MIDDLE) {
            if (h >= H_DESK) { const auto &d = st::desktops(); size_t i = size_t(h - H_DESK); if (i < d.list.size()) st::desk_remove(d.list[i].id); }
            return;
        }
        act(h);
    }
    void act(int h) {
        auto detach = [this](std::vector<std::string> argv) { launch::run(std::move(argv)); close(); };
        switch (h) {
        case H_WIFI_C: if (st::net().wifi_hw) st::wifi_set(!st::net().wifi_on); break;
        case H_IP: reveal_ip_ = !reveal_ip_; texts(); hots(); invalidate_block(B_NET); break;
        case H_WIFI_T: detach({"kcmshell6", "kcm_networkmanagement"}); break;
        case H_BT_C: if (st::bt().available) st::bt_set(!st::bt().on); break;
        case H_BT_T: detach({"kcmshell6", "kcm_bluetooth"}); break;
        case H_DARK: launch::run({"delay-darkmode", "toggle"}); break;
        case H_FOCUS: notify::set_dnd(!notify::dnd()); break;
        case H_SEG0: case H_SEG1: case H_SEG2: ask(h - H_SEG0); break;
        case H_GAME_C:
            game_on_ = !game_on_;   // optimistic; the status read corrects it
            texts(); invalidate_block(B_POWER);
            read_cmd({"sh", "-c", game_on_ ? "/usr/local/bin/delay-gamemode on; /usr/local/bin/delay-gamemode status"
                                           : "/usr/local/bin/delay-gamemode off; /usr/local/bin/delay-gamemode status"},
                     [this](int, std::string out) { game_parse(out); });
            break;
        case H_GAME_T: detach({"delay-settings", "power"}); break;
        case H_SND_GLYPH: st::mute_set(!st::audio().muted); break;
        case H_SND_TITLE: sinks_open_ = !sinks_open_; relayout(); break;
        case H_CAP: launch::app("org.delayos.Snip"); close(); break;
        case H_SET: launch::app("org.delayos.Settings"); close(); break;
        case H_LOCK: close(); session::lock(); break;
        case H_POWER: {
            // CC-29: power menu right-aligned to the button, 6 px gap; above it when the panel sits at the bottom
            Rect r = hot_rect(H_POWER);
            float right_x = r.x + r.w - 4;           // hot_rect adds 4 px
            int mx = edge_.right + int(kW - right_x);
            close_on_focus_loss = false;
            if (top_) power_menu(LayerSpec::AnchorTop | LayerSpec::AnchorRight, mx, 6 + int(r.y + r.h - 4 + 6), this);
            else power_menu(LayerSpec::AnchorBottom | LayerSpec::AnchorRight, mx, edge_.bottom + int(h_ - (r.y + 4) + 6), this);
            break;
        }
        case H_DESK_ADD: st::desk_add(); break;
        case H_SCRIM: case H_CANCEL: dismiss_card(); break;
        case H_OK: confirm(); break;
        default:
            if (h >= H_DESK) { const auto &d = st::desktops(); size_t i = size_t(h - H_DESK); if (i < d.list.size()) st::desk_switch(d.list[i].id); }
            else if (h >= H_SINK) {
                const auto &a = st::audio();
                size_t i = size_t(h - H_SINK);
                if (i < a.sinks.size()) st::sink_set_default(a.sinks[i].name);
                sinks_open_ = false;   // CC-28: collapses
                relayout();
            }
        }
    }
    void game_refresh() { read_cmd({"/usr/local/bin/delay-gamemode", "status"}, [this](int, std::string out) { game_parse(out); }); }
    void game_parse(const std::string &out) {
        std::string s = out;
        while (!s.empty() && (s.back() == '\n' || s.back() == ' ')) s.pop_back();
        size_t nl = s.rfind('\n');
        std::string last = nl == std::string::npos ? s : s.substr(nl + 1);
        bool on = last == "on";
        if (on != game_on_) { game_on_ = on; if (visible()) { texts(); invalidate_block(B_POWER); } }
    }

    // ---- sliders (CC-26): local value 1:1, backend at most every 30 ms, backend adopted again after 500 ms
    void slide_to(int which, float x) {
        float v = (x - kPad - 11) / 300.f;
        set_slider(which, std::max(0.f, std::min(1.f, v)));
    }
    void set_slider(int which, float v) {
        Slider &s = which == H_BR ? br_ : snd_;
        s.local = v;
        s.holding = true;
        s.last_input = Loop::now_us();
        texts();
        invalidate_block(which == H_BR ? B_BRIGHT : B_SOUND);
        uint64_t now = Loop::now_us();
        if (now - s.last_send >= 30000) send(which);
        else if (s.timer < 0) s.timer = Loop::get().after(int(30 - (now - s.last_send) / 1000), [this, which] {
            Slider &s = which == H_BR ? br_ : snd_;
            s.timer = -1;
            send(which);
        });
        if (s.release >= 0) Loop::get().cancel(s.release);
        s.release = Loop::get().after(500, [this, which] {
            Slider &s = which == H_BR ? br_ : snd_;
            s.release = -1;
            if (drag_slider_ == which) return;
            s.holding = false;
            s.sent = -1;
        });
    }
    void send(int which) {
        Slider &s = which == H_BR ? br_ : snd_;
        if (s.sent == s.local) return;
        s.sent = s.local;
        s.last_send = Loop::now_us();
        if (which == H_BR) st::bright_set(std::max(1, int(std::lround(s.local * float(st::bright().max)))));
        else st::vol_set(s.local);
    }
    void finish_slider(int which) {
        if (which != H_BR && which != H_SND) return;
        send(which);
        invalidate_block(which == H_BR ? B_BRIGHT : B_SOUND);
    }

    void key(const KeyEvent &e) override {
        if (power_menu_open() && power_menu_key(e)) return;
        if (!e.pressed) return;
        if (e.sym == XKB_KEY_Escape) { if (pending_ >= 0) dismiss_card(); else close(); return; }   // CC-34
        if ((e.sym == XKB_KEY_Return || e.sym == XKB_KEY_KP_Enter) && pending_ >= 0) { confirm(); return; }
        if (hover_ == H_BR || hover_ == H_SND) {
            Slider &s = hover_ == H_BR ? br_ : snd_;
            if (e.sym == XKB_KEY_Left) set_slider(hover_, std::max(0.f, s.local - .05f));
            if (e.sym == XKB_KEY_Right) set_slider(hover_, std::min(1.f, s.local + .05f));
        }
    }
    void keyboard_leave() override {
        // the power menu takes no keyboard: losing focus means another window was chosen (PM-08)
        power_menu_close();
        close_on_focus_loss = true;
        Popup::keyboard_leave();
    }
    void resized() override { relayout(); if (pending_ >= 0) card_texts(); }
};
}
DS_POPUP("controlcenter", ControlCenter);
// Win+N: "delay-shell query controlcenter notifications" right before "toggle controlcenter" (the QML shell ignores the
// query): the next open shows the notifications first and lights only the bell (global retest M19)
static void cc_queries() {
    bus::on_query("controlcenter", [](std::string_view v) {
        if (v == "notifications" && !popups::get("controlcenter")->shown()) cc_set_opener(cc_notes_opener(), true);
    });
}
static init::Reg cc_reg(1, cc_queries);
}
