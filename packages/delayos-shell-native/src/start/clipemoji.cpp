// 하는 일: 클립보드 기록 + 이모지 패널 "clipboard" / "emoji" (Meta+V, Meta+. , Meta+;). 360x460, 화면 오른쪽 아래.
//          클립보드 탭: 기록 카드(3 줄까지), 고정/삭제, 모두 지우기. 이모지 탭: 검색(한글 조합 중 글자 포함), 9 분류,
//          8 열 격자, 최근 사용. 처음 열 때 만들고, 닫힌 뒤 20 초면 표(이모지 목록, 글자 배치, 버퍼)를 내려놔요 (CE-29).
//          이모지 표는 start/emoji.inc (start/gen_emoji.py 로 만든 문자열 하나: 재배치가 없어 메모리에 안 올라와요).
// 부르는 곳: 팝업 등록부 (DS_POPUP "clipboard", "emoji"), delay-shell toggle|show|hide clipboard|emoji.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>
#include <sys/stat.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include "bar/bar.h"
#include "core/i18n.h"
#include "gfx/text.h"
#include "search/clip.h"
#include "search/field.h"
#include "search/ime.h"
#include "search/kit.h"
#include "start/unload.h"
#include "ui/popup.h"

namespace ds {
namespace {

constexpr float kW = 360, kH = 460;
constexpr float kPX = 8, kPY = 46;                 // page origin
constexpr float kPW = kW - 16, kPH = kH - 46 - 28; // page size
constexpr int kSwapMs = 150, kListMs = 160;
constexpr int kMaxRecent = 50;

// ---- emoji table: one literal, lines "emoji\tcat\ten\tko\tkeywords\n"
const char kEmoji[] =
#include "start/emoji.inc"
    ;

struct ERec { uint32_t off, len; uint8_t elen, cat; };
std::vector<ERec> g_table;                         // built on first use of the emoji tab, freed on unload

void load_table() {
    if (!g_table.empty()) return;
    g_table.reserve(2000);
    const char *p = kEmoji, *end = kEmoji + sizeof(kEmoji) - 1;
    while (p < end) {
        const char *nl = static_cast<const char *>(memchr(p, '\n', size_t(end - p)));
        if (!nl) nl = end;
        const char *tab = static_cast<const char *>(memchr(p, '\t', size_t(nl - p)));
        if (tab && tab + 1 < nl)
            g_table.push_back({uint32_t(p - kEmoji), uint32_t(nl - p), uint8_t(tab - p), uint8_t(tab[1] - '0')});
        p = nl + 1;
    }
}
std::string_view emoji_of(const ERec &r) { return {kEmoji + r.off, r.elen}; }

// ---- recent emoji: $XDG_DATA_HOME/delayos/emoji-recent (one per line); first run imports plasma-emojier's list
std::string data_dir() {
    const char *x = getenv("XDG_DATA_HOME");
    if (x && *x) return std::string(x) + "/delayos";
    const char *h = getenv("HOME");
    return std::string(h ? h : "/tmp") + "/.local/share/delayos";
}
std::vector<std::string> load_recent() {
    std::vector<std::string> v;
    std::string path = data_dir() + "/emoji-recent";
    if (FILE *f = fopen(path.c_str(), "re")) {
        char buf[256];
        while (fgets(buf, sizeof buf, f) && v.size() < kMaxRecent) {
            std::string s(buf);
            while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
            if (!s.empty()) v.push_back(std::move(s));
        }
        fclose(f);
        return v;
    }
    const char *xc = getenv("XDG_CONFIG_HOME");
    const char *h = getenv("HOME");
    std::string rc = (xc && *xc) ? std::string(xc) : std::string(h ? h : "") + "/.config";
    rc += "/plasma.emojierrc";
    if (FILE *f = fopen(rc.c_str(), "re")) {
        char buf[4096];
        while (fgets(buf, sizeof buf, f)) {
            std::string_view l(buf);
            if (l.substr(0, 7) != "recent=") continue;
            l.remove_prefix(7);
            while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.remove_suffix(1);
            while (!l.empty() && v.size() < kMaxRecent) {
                size_t c = l.find(',');
                std::string_view e = l.substr(0, c);
                if (!e.empty()) v.emplace_back(e);
                if (c == std::string_view::npos) break;
                l.remove_prefix(c + 1);
            }
            break;
        }
        fclose(f);
    }
    return v;
}
void save_recent(const std::vector<std::string> &v) {
    std::string dir = data_dir();
    mkdir(dir.c_str(), 0700);
    std::string tmp = dir + "/emoji-recent.tmp", path = dir + "/emoji-recent";
    if (FILE *f = fopen(tmp.c_str(), "we")) {
        for (auto &s : v) { fputs(s.c_str(), f); fputc('\n', f); }
        if (fclose(f) == 0) rename(tmp.c_str(), path.c_str());
    }
}

struct Cat { const char *id, *glyph, *title; };
const Cat kCats[9] = {
    {"recent", "clock", N_("Recently used")},     {"smileys", "smile", N_("Smileys and people")},
    {"animals", "paw", N_("Animals and nature")}, {"food", "utensils", N_("Food and drink")},
    {"travel", "plane", N_("Travel and places")}, {"activity", "ball", N_("Activities")},
    {"objects", "lightbulb", N_("Objects")},      {"symbols", "symbols", N_("Symbols")},
    {"flags", "flag", N_("Flags")}};

Color dim(Color c, float a) { return c.with_alpha(a); }

// greedy wrap of a clip into at most 3 lines (first 300 characters, CE-12); the last line ends in "…" when cut
void wrap(std::string_view src, float size, float scale, float maxw, std::vector<TextLayout> &out) {
    out.clear();
    std::string s;
    size_t i = 0;
    for (int n = 0; i < src.size() && n < 300; n++) {
        size_t j = kit::utf8_next(src, i);
        char ch = src[i];
        if (ch == '\r') {}
        else if (ch == '\t') s += ' ';
        else s.append(src.substr(i, j - i));
        i = j;
    }
    bool cut = i < src.size();
    std::string_view rest(s);
    TextLayout m;
    while (out.size() < 3) {
        size_t nl = rest.find('\n');
        std::string_view para = rest.substr(0, nl);
        bool more_after = nl != std::string_view::npos || cut;
        if (out.size() == 2) {
            // last line: everything left, elided at the end
            std::string last(para);
            if (more_after) last += "…";
            out.emplace_back().set(last, size, Weight::Normal, scale, maxw);
            return;
        }
        m.set(para, size, Weight::Normal, scale);
        if (m.width() <= maxw) {
            out.emplace_back().set(para, size, Weight::Normal, scale);
            if (nl == std::string_view::npos) return;
            rest.remove_prefix(nl + 1);
            continue;
        }
        // longest prefix (in characters) that fits
        std::vector<size_t> b;
        for (size_t k = kit::utf8_next(para, 0); k < para.size(); k = kit::utf8_next(para, k)) b.push_back(k);
        size_t lo = 0, hi = b.size();       // b[lo-1] fits; answer in [0, hi)
        while (lo < hi) {
            size_t mid = (lo + hi) / 2;
            m.set(para.substr(0, b[mid]), size, Weight::Normal, scale);
            if (m.width() <= maxw) lo = mid + 1; else hi = mid;
        }
        size_t brk = lo == 0 ? (b.empty() ? para.size() : b[0]) : b[lo - 1];
        size_t sp = para.substr(0, brk).find_last_of(' ');
        if (sp != std::string_view::npos && sp > 0) brk = sp + 1;
        out.emplace_back().set(para.substr(0, brk), size, Weight::Normal, scale);
        rest.remove_prefix(brk);
        while (!rest.empty() && rest.front() == ' ') rest.remove_prefix(1);
        if (rest.empty()) return;
    }
}

class ClipEmoji : public Popup {
public:
    enum Tab { Emoji, Clipboard };

    explicit ClipEmoji(Tab t, const char *name) : Popup([] {
        LayerSpec s;
        s.anchor = LayerSpec::AnchorBottom | LayerSpec::AnchorRight;
        s.width = int(kW);
        s.height = int(kH);
        s.margin[1] = 12;
        s.margin[2] = 53;
        s.ns = "delayos-popup";
        return s;
    }()), name_(name), home_(t), tab_(t) {
        field_.changed = [this] { emoji_sel_ = -1; filter(); invalidate(page_rect()); ime::update(this); };
        field_.moved = [this] { invalidate(search_rect()); ime::update(this); };
        ime::attach(this, [this]() -> TextField * { return tab_ == Emoji ? &field_ : nullptr; });
        conn_ = clip::changed.connect([this] { if (visible()) { sync_cards(true); invalidate(page_rect()); } else cards_dirty_ = true; });
    }
    ~ClipEmoji() override { ime::detach(this); clip::changed.disconnect(conn_); }

    void opened() override {
        unload::cancel(name_);
        // CE-03: 12 px from the right; bottom 10 px above the taskbar, or above the floating dock / system group
        set_margin(0, 12, Bar::split_layout() ? Bar::kDockGap + Bar::kDockH + 10 : 53, 0);
        // CE-04
        tab_ = home_;
        page_in_.set(1);
        clip_sel_ = 0;
        clip_scroll_ = 0;
        field_.clear();
        emoji_sel_ = -1;
        emoji_scroll_ = 0;
        if (tab_ == Emoji) enter_emoji();
        sync_cards(false);
        field_.focused = tab_ == Emoji;
        invalidate();
    }
    void about_to_hide() override {
        unload::later(name_, [this] {
            std::vector<ERec>().swap(g_table);
            std::vector<std::string>().swap(recent_);
            recent_loaded_ = false;
            std::vector<std::string_view>().swap(shown_);
            std::unordered_map<const char *, TextLayout>().swap(elay_);
            std::vector<Card>().swap(cards_);
            cards_dirty_ = true;
            if (used_emoji_) { text::trim(); used_emoji_ = false; }
        });
    }

    void resized() override {
        scale_ = scale();
        field_.layout(theme::T::fsBody, scale_);
        elay_.clear();
        for (auto &c : cards_) c.wrapped = false;
        invalidate();
    }

    bool animating() override {
        bool a = false;
        if (page_in_.running()) { a = true; invalidate(page_rect()); }
        if (esel_x_.running() || esel_y_.running()) { a = true; invalidate(grid_rect()); }
        bool lst = false;
        for (auto &c : cards_) lst |= c.y.running() || c.op.running() || c.dx.running();
        if (lst) { a = true; invalidate(list_rect()); }
        // drop cards whose removal finished
        size_t n = cards_.size();
        cards_.erase(std::remove_if(cards_.begin(), cards_.end(), [](const Card &c) { return c.dying && !c.op.running(); }),
                     cards_.end());
        if (cards_.size() != n) invalidate(list_rect());
        return a;
    }

    // ------------------------------------------------------------------ drawing
    void paint(Canvas &c, const Rect &dirty) override {
        const kit::Pal &p = kit::pal();
        c.clear(Rect{0, 0, float(w_), float(h_)});
        kit::frame(c, kW, kH, theme::T::rXl);
        paint_tabs(c, p);
        float k = page_in_.value();                     // 0 = just switched, 1 = settled
        float a = 0.5f + 0.5f * k, dx = (1 - k) * (tab_ == Emoji ? -14.f : 14.f);
        {
            kit::ClipScope cs(c, page_rect(), dirty);
            if (!cs.empty()) {
                if (tab_ == Clipboard) paint_clip(c, dirty, p, a, dx); else paint_emoji(c, dirty, p, a, dx);
            }
        }
        // CE-07
        kit::set_text(hint_, _("Click to copy, then paste with Ctrl+V"), theme::T::fsTiny, Weight::Normal, scale_);
        c.text(hint_, (kW - hint_.width()) / 2, kH - 8 - hint_.descent(), p.text3);
    }

    void paint_tabs(Canvas &c, const kit::Pal &p) {
        float x = 8;
        for (int i = 0; i < 2; i++) {
            Tab t = i == 0 ? Emoji : Clipboard;
            TextLayout &tl = tab_text_[i];
            kit::set_text(tl, i == 0 ? _("Emoji") : _("Clipboard"), theme::T::fsBody, Weight::SemiBold, scale_);
            Rect r{x, 8, 10 + 16 + 6 + tl.width() + 10, 30};
            tab_rect_[i] = r;
            bool on = tab_ == t;
            if (on) c.round(r, theme::T::rSm, p.dark ? Color::white(.10f) : Color::white(.60f));
            else if (hover_tab_ == i) c.round(r, theme::T::rSm, p.hover);
            kit::glyph(c, i == 0 ? "smile" : "clipboard", r.x + 10 + 8, r.y + 15, 16, on ? p.accent : p.text2);
            kit::text_mid(c, tl, r.x + 10 + 16 + 6, r.y + 15, on ? p.text1 : p.text2);
            if (on) c.round(Rect{r.x + (r.w - 16) / 2, r.y + r.h - 2, 16, 2}, 1, p.accent);
            x += r.w + 4;
        }
    }

    // ---- clipboard tab
    struct Card {
        std::string text;
        bool starred = false, dying = false, wrapped = false;
        std::vector<TextLayout> lines;
        float h = 40, lh = 16;
        kit::Tween y, op, dx;
    };

    void layout_card(Card &cd) {
        if (cd.wrapped) return;
        wrap(cd.text, theme::T::fsBody, scale_, kPW - 12 - 64, cd.lines);
        cd.lh = cd.lines.empty() ? 16.f : std::ceil(cd.lines[0].height());
        float th = float(cd.lines.size()) * cd.lh;
        cd.h = std::max(40.f, std::min(th, 54.f) + 24.f);
        cd.wrapped = true;
    }

    // match the cards to the history; animate = list motion (CE-16) while the panel is shown
    void sync_cards(bool animate) {
        if (!animate && !cards_dirty_ && !cards_.empty()) { relayout_cards(false); return; }
        cards_dirty_ = false;
        const auto &h = clip::history();
        const auto &t = theme::get();
        std::vector<Card> next;
        next.reserve(h.size());
        std::vector<bool> used(cards_.size(), false);
        for (auto &it : h) {
            Card cd;
            bool found = false;
            for (size_t j = 0; j < cards_.size(); j++)
                if (!used[j] && !cards_[j].dying && cards_[j].text == it.text) {
                    cd = std::move(cards_[j]);
                    used[j] = true;
                    found = true;
                    break;
                }
            if (!found) {
                cd.text = it.text;
                cd.op.set(1);
                cd.dx.set(0);
                cd.y.set(-1);
                if (animate) cd.op.go(1, t.ms(kListMs), .5f);
            }
            cd.starred = it.starred;
            next.push_back(std::move(cd));
        }
        // removed: slide right 48 px and fade (CE-16)
        if (animate && t.motion > 0)
            for (size_t j = 0; j < cards_.size(); j++)
                if (!used[j] && !cards_[j].dying) {
                    Card &d = cards_[j];
                    d.dying = true;
                    d.op.go(0, t.ms(170));
                    d.dx.go(48, t.ms(170));
                    next.push_back(std::move(d));
                }
        cards_ = std::move(next);
        relayout_cards(animate);
        int n = live_cards();
        if (clip_sel_ >= n) clip_sel_ = std::max(0, n - 1);
    }
    void relayout_cards(bool animate) {
        const auto &t = theme::get();
        float y = 0;
        for (auto &cd : cards_) {
            if (cd.dying) continue;
            layout_card(cd);
            if (cd.y.value() < 0 || !animate) cd.y.set(y);
            else if (cd.y.b != y) cd.y.go(y, t.ms(180));
            y += cd.h + 8;
        }
        list_h_ = std::max(0.f, y - 8);
        clamp_clip_scroll();
    }
    int live_cards() const { int n = 0; for (auto &c : cards_) n += !c.dying; return n; }
    Card *live(int i) { for (auto &c : cards_) if (!c.dying && i-- == 0) return &c; return nullptr; }

    Rect page_rect() const { return {kPX, kPY, kPW, kPH}; }
    Rect list_rect() const { return {kPX, kPY + 34, kPW, kPH - 34}; }
    Rect clear_rect() const { return {kPX + kPW - clear_w_, kPY, clear_w_, 24}; }
    void clamp_clip_scroll() { clip_scroll_ = std::clamp(clip_scroll_, 0.f, std::max(0.f, list_h_ - list_rect().h)); }

    Rect card_rect(const Card &cd) const {
        Rect l = list_rect();
        return {l.x + cd.dx.value(), l.y + cd.y.value() - clip_scroll_, kPW, cd.h};
    }
    Rect pin_rect(const Rect &r) const { return {r.x + r.w - 10 - 16 - 10 - 16 - 2, r.y + 8, 20, 20}; }
    Rect trash_rect(const Rect &r) const { return {r.x + r.w - 10 - 16 - 2, r.y + 8, 20, 20}; }

    void paint_clip(Canvas &c, const Rect &dirty, const kit::Pal &p, float a, float dx) {
        const auto &h = clip::history();
        kit::set_text(clip_title_, _("Clipboard history"), theme::T::fsHeader, Weight::SemiBold, scale_);
        c.text(clip_title_, kPX + dx, kPY + 4 + clip_title_.ascent(), dim(p.text1, a));
        if (!h.empty()) {
            kit::set_text(clear_text_, _("Clear all"), theme::T::fsSmall, Weight::Normal, scale_);
            clear_w_ = clear_text_.width() + 16;
            Rect r = clear_rect();
            r.x += dx;
            c.round(r, theme::T::rSm, dim(hover_clear_ ? p.pressed : p.buttonBg, a));
            kit::text_mid(c, clear_text_, r.x + 8, r.y + 12, dim(p.text1, a));
        }
        Rect l = list_rect();
        if (live_cards() == 0) {
            kit::set_text(clip_empty_, _("Items you copy will appear here."), theme::T::fsSmall, Weight::Normal, scale_);
            kit::text_mid(c, clip_empty_, kPX + (kPW - clip_empty_.width()) / 2 + dx, l.y + l.h / 2, dim(p.text2, a));
            return;
        }
        kit::ClipScope cs(c, l, dirty);
        if (cs.empty()) return;
        int idx = 0;
        for (auto &cd : cards_) {
            int me = cd.dying ? -1 : idx++;
            Rect r = card_rect(cd);
            r.x += dx;
            if (r.y + r.h < l.y || r.y > l.y + l.h) continue;
            float ca = a * cd.op.value();
            bool hov = me >= 0 && me == hover_card_;
            Color fill = p.dark ? Color::white(hov ? .10f : .07f) : Color::white(hov ? .80f : .65f);
            c.round(r, theme::T::rMd, dim(fill, ca));
            if (me >= 0 && me == clip_sel_ && kb_clip_) c.border(r, theme::T::rMd, 1.5f, dim(p.accent, ca));
            float ty = r.y + 12;
            float tw = kPW - 12 - 64;
            for (auto &ln : cd.lines) {
                float x = ln.rtl() ? r.x + 12 + tw - ln.width() : r.x + 12;
                c.text(ln, x, ty + ln.ascent(), dim(p.text1, ca));
                ty += cd.lh;
            }
            Rect pr = pin_rect(r), tr = trash_rect(r);
            Color pc = cd.starred ? p.accent : (me == hover_pin_ ? p.text1 : p.text2);
            kit::glyph(c, cd.starred ? "pin-filled" : "pin", pr.x + 10, pr.y + 10, 16, dim(pc, ca));
            kit::glyph(c, "trash", tr.x + 10, tr.y + 10, 16, dim(me == hover_trash_ ? p.text1 : p.text2, ca));
        }
    }

    // ---- emoji tab
    Rect search_rect() const { return {kPX, kPY, kPW, 32}; }
    bool searching() const { return !field_.display().empty(); }
    float title_y() const { return kPY + (searching() ? 42 : 78); }
    Rect grid_rect() const { float y = title_y() + 20; return {kPX, y, kPW, kPY + kPH - y}; }
    float cell_w() const { return kPW / 8; }
    Rect cat_rect(int i) const { float w = kPW / 9; return {kPX + w * float(i), kPY + 40, w, 30}; }
    Rect cell_rect(int i) const {
        Rect g = grid_rect();
        return {g.x + cell_w() * float(i % 8), g.y + 36 * float(i / 8) - emoji_scroll_, cell_w(), 36};
    }
    float grid_h() const { return 36.f * float((shown_.size() + 7) / 8); }
    void clamp_emoji_scroll() { emoji_scroll_ = std::clamp(emoji_scroll_, 0.f, std::max(0.f, grid_h() - grid_rect().h)); }

    void enter_emoji() {
        load_table();
        if (!recent_loaded_) { recent_ = load_recent(); recent_loaded_ = true; }
        cat_ = recent_.empty() ? 1 : 0;
        used_emoji_ = true;
        filter();
    }

    void filter() {
        if (tab_ != Emoji) return;
        load_table();             // the other panel name may have unloaded the shared table
        shown_.clear();
        if (searching()) {
            // CE-26: name, Korean name and keywords (lower case in the table), composing Hangul included
            std::string q;
            for (char ch : field_.display()) q += (ch >= 'A' && ch <= 'Z') ? char(ch + 32) : ch;
            for (auto &r : g_table) {
                std::string_view line(kEmoji + r.off + r.elen, r.len - r.elen);
                if (line.find(q) != std::string_view::npos) shown_.push_back(emoji_of(r));
            }
        } else if (cat_ == 0) {
            for (auto &s : recent_) shown_.emplace_back(s);
        } else {
            for (auto &r : g_table) if (r.cat == cat_) shown_.push_back(emoji_of(r));
        }
        emoji_scroll_ = 0;
        if (emoji_sel_ >= int(shown_.size())) emoji_sel_ = -1;
    }

    TextLayout &emoji_layout(std::string_view e) {
        if (elay_.size() > 600) elay_.clear();
        auto it = elay_.find(e.data());
        if (it != elay_.end()) return it->second;
        TextLayout &t = elay_[e.data()];
        t.set(e, 22, Weight::Normal, scale_);
        return t;
    }

    void paint_emoji(Canvas &c, const Rect &dirty, const kit::Pal &p, float a, float dx) {
        // CE-20 search box
        Rect sb = search_rect();
        sb.x += dx;
        c.round(sb, theme::T::rSm, dim(p.dark ? Color::white(.08f) : Color::white(.60f), a));
        kit::glyph(c, "search", sb.x + 10 + 7, sb.y + 16, 14, dim(p.text2, a));
        kit::set_text(placeholder_, _("Search emoji"), theme::T::fsBody, Weight::Normal, scale_);
        field_.paint(c, Rect{sb.x + 32, sb.y, sb.w - 42, 32}, dirty, dim(p.text1, a), dim(p.text3, a),
                     dim(p.accentSoft, a), &placeholder_);
        if (field_.focused) c.round(Rect{sb.x + 6, sb.y + 30, sb.w - 12, 2}, 1, dim(p.accent, a));
        // CE-21 categories
        if (!searching()) {
            for (int i = 0; i < 9; i++) {
                Rect r = cat_rect(i);
                r.x += dx;
                bool on = cat_ == i;
                if (on) c.round(r, theme::T::rSm, dim(p.buttonBg, a));
                else if (hover_cat_ == i) c.round(r, theme::T::rSm, dim(p.hover, a));
                kit::glyph(c, kCats[i].glyph, r.x + r.w / 2, r.y + 15, 16, dim(on ? p.accent : p.text2, a));
                if (on) c.round(Rect{r.x + (r.w - 12) / 2, r.y + r.h - 2, 12, 2}, 1, dim(p.accent, a));
            }
        }
        // CE-23 section title
        kit::set_text(section_, searching() ? _("Search results") : _(kCats[cat_].title), theme::T::fsSmall,
                      Weight::SemiBold, scale_);
        c.text(section_, kPX + dx, title_y() + section_.ascent(), dim(p.text2, a));
        Rect g = grid_rect();
        if (shown_.empty()) {
            // CE-25
            kit::set_text(grid_empty_, cat_ == 0 && !searching() ? _("No recently used emoji.") : _("No results"),
                          theme::T::fsSmall, Weight::Normal, scale_);
            kit::text_mid(c, grid_empty_, kPX + (kPW - grid_empty_.width()) / 2 + dx, g.y + 40, dim(p.text2, a));
            return;
        }
        kit::ClipScope cs(c, g, dirty);
        if (cs.empty()) return;
        int first = std::max(0, int(emoji_scroll_ / 36) * 8);
        int last = std::min(int(shown_.size()), (int((emoji_scroll_ + g.h) / 36) + 1) * 8);
        if (hover_emoji_ >= first && hover_emoji_ < last && hover_emoji_ != emoji_sel_) {
            Rect r = cell_rect(hover_emoji_);
            c.round(Rect{r.x + (r.w - 32) / 2 + dx, r.y + 2, 32, 32}, theme::T::rSm, dim(p.hoverStrong, a));
        }
        if (emoji_sel_ >= 0) {
            // CE-28: sliding selection
            Rect s{esel_x_.value() + dx, esel_y_.value() - emoji_scroll_, 32, 32};
            c.round(s, theme::T::rSm, dim(p.accentSoft, a));
            c.border(s, theme::T::rSm, 2, dim(p.accent, a));
        }
        for (int i = first; i < last; i++) {
            Rect r = cell_rect(i);
            if (r.y + r.h < dirty.y || r.y > dirty.y + dirty.h) continue;
            TextLayout &t = emoji_layout(shown_[size_t(i)]);
            kit::text_mid(c, t, r.x + (r.w - t.width()) / 2 + dx, r.y + 18, dim(p.text1, a));
        }
    }

    void move_emoji_sel(int i, bool slide) {
        if (shown_.empty()) { emoji_sel_ = -1; return; }
        i = std::clamp(i, 0, int(shown_.size()) - 1);
        Rect r = cell_rect(i);
        float x = r.x + (r.w - 32) / 2, y = r.y + 2 + emoji_scroll_;
        const auto &t = theme::get();
        if (emoji_sel_ < 0 || !slide) { esel_x_.set(x); esel_y_.set(y); }
        else { esel_x_.go(x, t.ms(theme::T::slideMs)); esel_y_.go(y, t.ms(theme::T::slideMs)); }
        emoji_sel_ = i;
        // keep it in view
        Rect g = grid_rect();
        float top = 36.f * float(i / 8);
        if (top < emoji_scroll_) emoji_scroll_ = top;
        else if (top + 36 > emoji_scroll_ + g.h) emoji_scroll_ = top + 36 - g.h;
        clamp_emoji_scroll();
        invalidate(grid_rect());
    }

    void pick_emoji(int i) {
        if (i < 0 || i >= int(shown_.size())) return;
        std::string e(shown_[size_t(i)]);
        kit::copy_text(e);
        // CE-27: recent, newest first
        recent_.erase(std::remove(recent_.begin(), recent_.end(), e), recent_.end());
        recent_.insert(recent_.begin(), e);
        if (recent_.size() > kMaxRecent) recent_.resize(kMaxRecent);
        save_recent(recent_);
        shown_.clear();               // views into recent_ are stale now
        elay_.clear();                // keyed by address: recent_ strings moved
        close();
    }

    void switch_tab(Tab t) {
        if (tab_ == t) return;
        tab_ = t;
        const auto &th = theme::get();
        page_in_.go(1, th.ms(kSwapMs), 0);       // CE-06
        hover_card_ = hover_pin_ = hover_trash_ = hover_cat_ = hover_emoji_ = -1;
        if (t == Emoji) {
            if (g_table.empty()) enter_emoji(); else filter();
            field_.focused = true;
        } else {
            field_.focused = false;
            sync_cards(false);
        }
        ime::update(this);
        invalidate();
    }

    // ------------------------------------------------------------------ input
    void key(const KeyEvent &e) override {
        if (!e.pressed) return;
        if (e.sym == XKB_KEY_Escape) { close(); return; }
        if (e.sym == XKB_KEY_Tab || e.sym == XKB_KEY_ISO_Left_Tab) {
            switch_tab(tab_ == Emoji ? Clipboard : Emoji);
            return;
        }
        if (tab_ == Clipboard) key_clip(e); else key_emoji(e);
    }

    void key_clip(const KeyEvent &e) {
        int n = live_cards();
        switch (e.sym) {
        case XKB_KEY_Down: case XKB_KEY_Up:
            if (n == 0) return;
            kb_clip_ = true;
            clip_sel_ = std::clamp(clip_sel_ + (e.sym == XKB_KEY_Down ? 1 : -1), 0, n - 1);
            if (Card *cd = live(clip_sel_)) {
                float top = cd->y.b, bot = top + cd->h, lh = list_rect().h;
                if (top < clip_scroll_) clip_scroll_ = top;
                else if (bot > clip_scroll_ + lh) clip_scroll_ = bot - lh;
                clamp_clip_scroll();
            }
            invalidate(list_rect());
            return;
        case XKB_KEY_Return: case XKB_KEY_KP_Enter:
            if (n > 0) { clip::pick(size_t(clip_sel_)); close(); }
            return;
        case XKB_KEY_Delete: case XKB_KEY_KP_Delete:
            if (n > 0) { kb_clip_ = true; clip::remove(size_t(clip_sel_)); }   // sync_cards keeps the selection in range
            return;
        default:
            return;               // the clipboard tab has no text field

        }
    }

    void key_emoji(const KeyEvent &e) {
        int n = int(shown_.size());
        switch (e.sym) {
        case XKB_KEY_Down:
            if (n == 0) return;
            if (emoji_sel_ < 0) move_emoji_sel(0, false);
            else if (emoji_sel_ + 8 < n) move_emoji_sel(emoji_sel_ + 8, true);
            field_.focused = false;
            invalidate(search_rect());
            return;
        case XKB_KEY_Up:
            if (emoji_sel_ < 0) return;
            if (emoji_sel_ < 8) { emoji_sel_ = -1; field_.focused = true; invalidate(page_rect()); ime::update(this); }
            else move_emoji_sel(emoji_sel_ - 8, true);
            return;
        case XKB_KEY_Left: case XKB_KEY_Right:
            if (emoji_sel_ >= 0) { move_emoji_sel(emoji_sel_ + (e.sym == XKB_KEY_Right ? 1 : -1), true); return; }
            break;
        case XKB_KEY_Return: case XKB_KEY_KP_Enter:
            if (field_.preedit().empty()) { pick_emoji(emoji_sel_ >= 0 ? emoji_sel_ : 0); return; }
            break;
        default: break;
        }
        // typing: back to the text, selection cleared (CE-28)
        if (emoji_sel_ >= 0 && (e.utf8[0] || e.sym == XKB_KEY_BackSpace)) {
            emoji_sel_ = -1;
            field_.focused = true;
            invalidate(page_rect());
        }
        if (field_.key(e)) return;
        if (e.utf8[0] && !e.ctrl && !e.alt && static_cast<unsigned char>(e.utf8[0]) >= 0x20) field_.insert(e.utf8);
    }

    void pointer_motion(float x, float y) override {
        int ht = -1;
        for (int i = 0; i < 2; i++) if (tab_rect_[i].contains(x, y)) ht = i;
        if (ht != hover_tab_) { hover_tab_ = ht; invalidate(Rect{0, 0, kW, 42}); }
        if (tab_ == Clipboard) {
            bool hc = !clip::history().empty() && clear_rect().contains(x, y);
            if (hc != hover_clear_) { hover_clear_ = hc; invalidate(clear_rect()); }
            int hcard = -1, hpin = -1, htr = -1;
            if (list_rect().contains(x, y)) {
                int i = 0;
                for (auto &cd : cards_) {
                    if (cd.dying) continue;
                    Rect r = card_rect(cd);
                    if (r.contains(x, y)) {
                        hcard = i;
                        if (pin_rect(r).contains(x, y)) hpin = i;
                        if (trash_rect(r).contains(x, y)) htr = i;
                    }
                    i++;
                }
            }
            if (hcard != hover_card_ || hpin != hover_pin_ || htr != hover_trash_) {
                hover_card_ = hcard; hover_pin_ = hpin; hover_trash_ = htr;
                invalidate(list_rect());
            }
        } else {
            int hcat = -1, he = -1;
            if (!searching()) for (int i = 0; i < 9; i++) if (cat_rect(i).contains(x, y)) hcat = i;
            if (hcat != hover_cat_) { hover_cat_ = hcat; invalidate(Rect{kPX, kPY + 40, kPW, 30}); }
            Rect g = grid_rect();
            if (g.contains(x, y)) {
                int col = std::clamp(int((x - g.x) / cell_w()), 0, 7);
                int row = int((y - g.y + emoji_scroll_) / 36);
                int i = row * 8 + col;
                if (i < int(shown_.size())) he = i;
            }
            if (he != hover_emoji_) {
                if (hover_emoji_ >= 0) invalidate(cell_rect(hover_emoji_));
                hover_emoji_ = he;
                if (he >= 0) invalidate(cell_rect(he));
            }
        }
    }
    void pointer_leave() override { pointer_motion(-1, -1); }

    void pointer_button(uint32_t b, bool pressed, float x, float y) override {
        if (!pressed || b != 0x110) return;   // BTN_LEFT
        for (int i = 0; i < 2; i++)
            if (tab_rect_[i].contains(x, y)) { switch_tab(i == 0 ? Emoji : Clipboard); return; }
        if (tab_ == Clipboard) {
            if (!clip::history().empty() && clear_rect().contains(x, y)) { clip::clear(); return; }
            if (!list_rect().contains(x, y)) return;
            int i = 0;
            for (auto &cd : cards_) {
                if (cd.dying) continue;
                Rect r = card_rect(cd);
                if (r.contains(x, y)) {
                    if (pin_rect(r).contains(x, y)) { clip::toggle_star(size_t(i)); return; }
                    if (trash_rect(r).contains(x, y)) { clip::remove(size_t(i)); return; }
                    clip::pick(size_t(i));          // CE-14
                    close();
                    return;
                }
                i++;
            }
        } else {
            if (search_rect().contains(x, y)) {
                if (emoji_sel_ >= 0 || !field_.focused) { emoji_sel_ = -1; field_.focused = true; invalidate(page_rect()); }
                return;
            }
            if (!searching())
                for (int i = 0; i < 9; i++)
                    if (cat_rect(i).contains(x, y)) {
                        if (cat_ != i) { cat_ = i; emoji_sel_ = -1; filter(); invalidate(page_rect()); }
                        return;
                    }
            if (hover_emoji_ >= 0 && grid_rect().contains(x, y)) pick_emoji(hover_emoji_);
        }
    }

    void pointer_axis(float, float dy) override {
        if (tab_ == Clipboard) {
            float o = clip_scroll_;
            clip_scroll_ += dy;
            clamp_clip_scroll();
            if (o != clip_scroll_) invalidate(list_rect());
        } else {
            float o = emoji_scroll_;
            emoji_scroll_ += dy;
            clamp_emoji_scroll();
            if (o != emoji_scroll_) { hover_emoji_ = -1; invalidate(grid_rect()); }
        }
    }

private:
    const char *name_;
    Tab home_, tab_;
    float scale_ = 1;
    TextField field_;
    int conn_ = -1;
    kit::Tween page_in_;
    TextLayout tab_text_[2], hint_, clip_title_, clear_text_, clip_empty_, placeholder_, section_, grid_empty_;
    Rect tab_rect_[2]{};
    int hover_tab_ = -1;
    // clipboard
    std::vector<Card> cards_;
    bool cards_dirty_ = true, kb_clip_ = true, hover_clear_ = false;
    int clip_sel_ = 0, hover_card_ = -1, hover_pin_ = -1, hover_trash_ = -1;
    float clip_scroll_ = 0, list_h_ = 0, clear_w_ = 80;
    // emoji
    std::vector<std::string> recent_;
    bool recent_loaded_ = false, used_emoji_ = false;
    std::vector<std::string_view> shown_;
    std::unordered_map<const char *, TextLayout> elay_;
    int cat_ = 1, emoji_sel_ = -1, hover_cat_ = -1, hover_emoji_ = -1;
    float emoji_scroll_ = 0;
    kit::Tween esel_x_, esel_y_;
};

// two names, one look: "clipboard" opens on the clipboard tab, "emoji" on the emoji tab (CE-01, CE-02)
struct ClipPanel : ClipEmoji { ClipPanel() : ClipEmoji(Clipboard, "clipboard") {} };
struct EmojiPanel : ClipEmoji { EmojiPanel() : ClipEmoji(Emoji, "emoji") {} };

} // namespace
DS_POPUP("clipboard", ClipPanel);
DS_POPUP("emoji", EmojiPanel);
} // namespace ds
