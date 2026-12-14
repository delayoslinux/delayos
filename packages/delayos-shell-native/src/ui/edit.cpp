// 하는 일: libdelayui 글자 입력 (ui/edit.h): TextField(한 줄, TField 모양)와 TextArea(여러 줄 편집기).
// 부르는 곳: libdelayui 를 쓰는 앱.
#include "ui/edit.h"
#include "core/i18n.h"
#include "core/loop.h"
#include "ui/controls.h"
#include "ui/theme.h"
#include "ui/window.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ds::ui {
using theme::T;

// ---------------------------------------------------------------- UTF-8 / word motion
size_t utf8_prev(const std::string &s, size_t i) {
    if (i == 0) return 0;
    i--;
    while (i > 0 && (uint8_t(s[i]) & 0xC0) == 0x80) i--;
    return i;
}
size_t utf8_next(const std::string &s, size_t i) {
    if (i >= s.size()) return s.size();
    i++;
    while (i < s.size() && (uint8_t(s[i]) & 0xC0) == 0x80) i++;
    return i;
}
static bool word_char(const std::string &s, size_t i) {
    uint8_t c = uint8_t(s[i]);
    if (c >= 0x80) return true;   // letters of other scripts (Hangul, CJK …) count as word characters
    return std::isalnum(c) || c == '_';
}
size_t word_left(const std::string &s, size_t i) {
    while (i > 0) { size_t p = utf8_prev(s, i); if (word_char(s, p)) break; i = p; }
    while (i > 0) { size_t p = utf8_prev(s, i); if (!word_char(s, p)) break; i = p; }
    return i;
}
size_t word_right(const std::string &s, size_t i) {
    while (i < s.size() && !word_char(s, i)) i = utf8_next(s, i);
    while (i < s.size() && word_char(s, i)) i = utf8_next(s, i);
    return i;
}

// ---------------------------------------------------------------- EditCore (undo groups typing between seals)
void EditCore::push(Step s) {
    redo_.clear();
    if (!seal_ && !undo_.empty()) {
        Step &l = undo_.back();
        // typing continues the last insert; backspace continues the last delete
        if (s.removed.empty() && l.removed.empty() && s.at == l.at + l.added.size()) {
            l.added += s.added; l.cur_after = s.cur_after; return;
        }
        if (s.added.empty() && l.added.empty() && s.at + s.removed.size() == l.at) {
            l.removed = s.removed + l.removed; l.at = s.at; l.cur_after = s.cur_after; return;
        }
    }
    undo_.push_back(std::move(s));
    if (undo_.size() > 500) undo_.erase(undo_.begin());
    seal_ = false;
}
void EditCore::insert(const std::string &s) {
    size_t a = sel_a(), b = sel_b();
    Step st{a, text.substr(a, b - a), s, cur, a + s.size()};
    if (a != b) seal_ = true;
    text.replace(a, b - a, s);
    note(a, b - a, s.size());
    cur = anchor = a + s.size();
    if (s.find_first_of(" \n\t") != std::string::npos) { push(std::move(st)); seal_ = true; }
    else push(std::move(st));
}
void EditCore::erase(size_t a, size_t b) {
    if (b <= a) return;
    Step st{a, text.substr(a, b - a), {}, cur, a};
    text.erase(a, b - a);
    note(a, b - a, 0);
    cur = anchor = a;
    push(std::move(st));
}
// one region [a, b) of the text as it is now that holds every change since the last layout, and the total
// length difference: the lines outside it are as before, the ones after it moved by delta
void EditCore::note(size_t at, size_t removed, size_t added) {
    long d = long(added) - long(removed);
    if (!dirty.any) { dirty.any = true; dirty.a = at; dirty.b = at + added; dirty.delta = d; return; }
    size_t b = dirty.b;
    if (b > at) b = b >= at + removed ? size_t(long(b) + d) : at + added;
    dirty.a = std::min(dirty.a, at);
    dirty.b = std::max(b, at + added);
    dirty.delta += d;
}
void EditCore::set(const std::string &s) {
    dirty.any = dirty.full = true;
    text = s;
    cur = anchor = std::min(cur, text.size());
    while (cur > 0 && cur < text.size() && (uint8_t(text[cur]) & 0xC0) == 0x80) cur--;
    anchor = cur;
    undo_.clear(); redo_.clear(); seal_ = true;
}
bool EditCore::undo() {
    if (undo_.empty()) return false;
    Step s = std::move(undo_.back());
    undo_.pop_back();
    text.replace(s.at, s.added.size(), s.removed);
    note(s.at, s.added.size(), s.removed.size());
    cur = anchor = std::min(s.cur_before, text.size());
    redo_.push_back(std::move(s));
    seal_ = true;
    return true;
}
bool EditCore::redo() {
    if (redo_.empty()) return false;
    Step s = std::move(redo_.back());
    redo_.pop_back();
    text.replace(s.at, s.removed.size(), s.added);
    note(s.at, s.removed.size(), s.added.size());
    cur = anchor = std::min(s.cur_after, text.size());
    undo_.push_back(std::move(s));
    seal_ = true;
    return true;
}

// the editing context menu (복사/붙여넣기 …), shared by both editors
template <class E> static void edit_menu(E *ed, EditCore &e, float x, float y, bool ro, std::function<void()> changed) {
    Window *w = ed->window();
    if (!w) return;
    std::vector<MenuItem> m;
    auto item = [](const char *t, const char *g, const char *k, bool en, std::function<void()> f) {
        MenuItem i; i.text = t; i.glyph = g; i.shortcut = k; i.enabled = en; i.fn = std::move(f); return i;
    };
    bool sel = e.has_sel();
    m.push_back(item(_("Undo"), "undo", "Ctrl+Z", !ro, [ed, &e, changed] { if (e.undo()) changed(); }));
    m.push_back(MenuItem::sep());
    m.push_back(item(_("Cut"), "scissors", "Ctrl+X", sel && !ro, [&e, changed] { Wl::get().set_clipboard(e.selected()); e.seal(); e.erase_sel(); changed(); }));
    m.push_back(item(_("Copy"), "copy", "Ctrl+C", sel, [&e] { Wl::get().set_clipboard(e.selected()); }));
    m.push_back(item(_("Paste"), "clipboard", "Ctrl+V", !ro, [ed, changed] {
        Wl::get().paste([ed, changed](const std::string &s) { if (!s.empty()) { ed->paste_text(s); changed(); } });
    }));
    m.push_back(MenuItem::sep());
    m.push_back(item(_("Select all"), "", "Ctrl+A", !e.text.empty(), [ed] { ed->select_all(); }));
    Menu::popup(w, x, y, std::move(m), 200);
}

// ---------------------------------------------------------------- TextField (TField)
TextField::TextField(std::string ph, std::function<void(const std::string &)> f) : placeholder(std::move(ph)), changed(std::move(f)) {
    ph_.size = T::fsBody;
}

void TextField::set_text(const std::string &t) {
    if (t == e_.text) return;
    e_.set(t);
    e_.cur = e_.anchor = e_.text.size();
    relay();
    update();
    if (Window *w = window()) if (w->focused() == this) w->ime_update();
}
void TextField::select_all() { e_.anchor = 0; e_.cur = e_.text.size(); update(); }
void TextField::paste_text(const std::string &s) {
    std::string one = s;
    for (auto &ch : one) if (ch == '\n' || ch == '\r' || ch == '\t') ch = ' ';
    e_.seal();
    e_.insert(one);
    edited();
}

Size TextField::measure(float) { return {240, 30}; }

Rect TextField::clear_rect() const {
    float x = rect.x + rect.w - ((!glyph.empty() && glyph_right) ? 28 : 6) - 22 - 2;
    return {x, rect.y + (rect.h - 22) / 2, 22, 22};
}
Rect TextField::text_box() const {
    float l = (!glyph.empty() && !glyph_right) ? 28 : 10;
    float r = ((!glyph.empty() && glyph_right) ? 28 : 10) + ((clearable && !e_.text.empty()) ? 26 : 0);
    return {rect.x + l, rect.y, std::max(1.f, rect.w - l - r), rect.h};
}

void TextField::relay() {
    float s = scale();
    if (password) {
        display_.clear();
        for (size_t i = 0; i < e_.text.size(); i = utf8_next(e_.text, i)) display_ += "\xE2\x80\xA2";
    } else display_ = e_.text;
    std::string shown = display_;
    if (!e_.preedit.empty()) shown.insert(password ? 0 : e_.cur, e_.preedit);
    lay_.set(shown, T::fsBody, Weight::Normal, s);
    lay_scale_ = s;
}

// byte offset in the shown string (preedit inserted at the caret) -> in e_.text
static size_t to_display(const std::string &text, size_t i, bool password) {
    if (!password) return i;
    size_t n = 0;
    for (size_t k = 0; k < i && k < text.size(); k = utf8_next(text, k)) n++;
    return n * 3;
}
static size_t from_display(const std::string &text, size_t d, bool password) {
    if (!password) return std::min(d, text.size());
    size_t n = d / 3, i = 0;
    while (n-- > 0 && i < text.size()) i = utf8_next(text, i);
    return i;
}

size_t TextField::index_at(float x) const {
    Rect b = text_box();
    size_t d = lay_.hit(x - b.x + scroll_);
    if (!e_.preedit.empty()) {
        size_t c = to_display(e_.text, e_.cur, password);
        if (d > c && d <= c + e_.preedit.size()) d = c;
        else if (d > c) d -= e_.preedit.size();
    }
    return from_display(e_.text, d, password);
}

void TextField::paint(Canvas &c, const Rect &) {
    const theme::T &t = theme::get();
    float o = op() * (enabled ? 1 : .5f / .4f);
    if (lay_scale_ != c.scale()) relay();
    bool foc = has_focus();
    float rad = underline ? T::rXs : radius < 0 ? rect.h / 2 : radius;
    c.round(rect, rad, t.field().with_alpha(o));
    if (underline) {
        float h = foc ? 2 : 1;
        c.fill({rect.x, rect.y + rect.h - h, rect.w, h}, (foc ? t.accent : t.fieldBorder()).with_alpha(o));
    } else
        c.border(rect, rad, 1, (foc ? t.accent : hovered() ? t.fieldHoverBorder() : t.fieldBorder()).with_alpha(o));
    if (!glyph.empty()) {
        float gx = glyph_right ? rect.x + rect.w - 22 - ((clearable && !e_.text.empty()) ? 26 : 0) : rect.x + 9;
        draw_glyph(c, glyph, gx + 7, rect.y + rect.h / 2, 14, t.text2().with_alpha(o));
    }
    if (clearable && !e_.text.empty()) {
        Rect cr = clear_rect();
        Window *w = window();
        if (w && hovered() && cr.contains(w->mouse_x(), w->mouse_y()))
            c.round(cr, T::rSm, t.hoverStrong().with_alpha(o));
        draw_glyph(c, "x", cr.x + 11, cr.y + 11, 14, t.text2().with_alpha(o));
    }
    Rect b = text_box();
    c.push_clip(b);
    float bl = b.y + std::round((b.h - lay_.height()) / 2) + lay_.ascent();
    if (e_.text.empty() && e_.preedit.empty()) {
        if (!placeholder.empty()) {
            ph_.str = placeholder;
            c.text(ph_.at(c.scale(), b.w), b.x, bl, t.text3().with_alpha(o));
        }
    }
    // keep the caret inside the box
    size_t dc = to_display(e_.text, e_.cur, password);
    float cx = lay_.caret_x(dc + (e_.pre_cur >= 0 ? size_t(e_.pre_cur) : e_.preedit.size()));
    if (cx - scroll_ > b.w - 2) scroll_ = cx - b.w + 2;
    if (cx - scroll_ < 0) scroll_ = std::max(0.f, cx - 8);
    if (lay_.width() - scroll_ < b.w - 2) scroll_ = std::max(0.f, lay_.width() - b.w + 2);
    float x0 = b.x - scroll_;
    if (e_.has_sel() && e_.preedit.empty()) {
        float sa = lay_.caret_x(to_display(e_.text, e_.sel_a(), password));
        float sb = lay_.caret_x(to_display(e_.text, e_.sel_b(), password));
        if (sa > sb) std::swap(sa, sb);
        c.fill({x0 + sa, b.y + (b.h - 18) / 2, sb - sa, 18}, t.accent.with_alpha(o * (foc ? 1 : .5f)));
    }
    c.text(lay_, x0, bl, t.text1().with_alpha(o));
    if (!e_.preedit.empty()) {
        float pa = lay_.caret_x(dc), pb = lay_.caret_x(dc + e_.preedit.size());
        if (pa > pb) std::swap(pa, pb);
        c.fill({x0 + pa, bl + 2, pb - pa, 1}, t.text1().with_alpha(o));
    }
    caret_ = {x0 + cx, b.y + (b.h - 18) / 2, 1, 18};
    if (foc && !read_only) c.fill(caret_, t.text1().with_alpha(o));
    c.pop_clip();
}

void TextField::edited() {
    relay();
    update();
    if (Window *w = window()) w->ime_update();
    if (changed) changed(e_.text);
}

bool TextField::on_press(float x, float y, int b) {
    if (clearable && !e_.text.empty() && clear_rect().contains(x, y) && b == BTN_LEFT) {
        e_.seal();
        e_.cur = e_.anchor = 0;
        e_.anchor = e_.text.size();
        e_.erase_sel();
        edited();
        if (cleared) cleared();
        return true;
    }
    focus();
    if (b == BTN_RIGHT) {
        edit_menu(this, e_, x, y, read_only, [this] { edited(); });
        return true;
    }
    if (b != BTN_LEFT) return false;
    size_t i = index_at(x);
    e_.cur = i;
    if (!mod_active("Shift")) e_.anchor = i;
    e_.seal();
    update();
    if (Window *w = window()) w->ime_update();
    return true;
}
void TextField::on_drag(float x, float) {
    e_.cur = index_at(x);
    update();
}
void TextField::on_double_click(float x, float) {
    size_t i = index_at(x);
    e_.anchor = word_left(e_.text, i < e_.text.size() ? utf8_next(e_.text, i) : i);
    e_.cur = word_right(e_.text, i);
    update();
}
void TextField::on_focus(bool on) {
    if (!on) { e_.preedit.clear(); e_.pre_cur = -1; relay(); }
    update();
}

bool TextField::on_key(const KeyEvent &k) {
    if (!k.pressed) return false;
    std::string &s = e_.text;
    bool sh = k.shift;
    auto move = [&](size_t to) { e_.cur = to; if (!sh) e_.anchor = to; e_.seal(); update(); if (Window *w = window()) w->ime_update(); };
    if (k.ctrl) {
        switch (k.sym) {
        case XKB_KEY_a: case XKB_KEY_A: select_all(); return true;
        case XKB_KEY_c: case XKB_KEY_C: if (e_.has_sel() && !password) Wl::get().set_clipboard(e_.selected()); return true;
        case XKB_KEY_x: case XKB_KEY_X:
            if (e_.has_sel() && !password && !read_only) { Wl::get().set_clipboard(e_.selected()); e_.seal(); e_.erase_sel(); edited(); }
            return true;
        case XKB_KEY_v: case XKB_KEY_V:
            if (!read_only) Wl::get().paste([this](const std::string &t) { if (!t.empty()) paste_text(t); });
            return true;
        case XKB_KEY_z: case XKB_KEY_Z:
            if (!read_only && (k.shift ? e_.redo() : e_.undo())) edited();
            return true;
        case XKB_KEY_y: case XKB_KEY_Y: if (!read_only && e_.redo()) edited(); return true;
        case XKB_KEY_Left: move(word_left(s, e_.cur)); return true;
        case XKB_KEY_Right: move(word_right(s, e_.cur)); return true;
        case XKB_KEY_BackSpace:
            if (read_only) return true;
            if (e_.has_sel()) e_.erase_sel(); else e_.erase(word_left(s, e_.cur), e_.cur);
            edited();
            return true;
        case XKB_KEY_Delete:
            if (read_only) return true;
            if (e_.has_sel()) e_.erase_sel(); else e_.erase(e_.cur, word_right(s, e_.cur));
            edited();
            return true;
        default: return false;
        }
    }
    switch (k.sym) {
    case XKB_KEY_Left: move(e_.has_sel() && !sh ? e_.sel_a() : utf8_prev(s, e_.cur)); return true;
    case XKB_KEY_Right: move(e_.has_sel() && !sh ? e_.sel_b() : utf8_next(s, e_.cur)); return true;
    case XKB_KEY_Home: case XKB_KEY_KP_Home: move(0); return true;
    case XKB_KEY_End: case XKB_KEY_KP_End: move(s.size()); return true;
    case XKB_KEY_BackSpace:
        if (read_only) return true;
        if (e_.has_sel()) { e_.seal(); e_.erase_sel(); } else if (e_.cur > 0) e_.erase(utf8_prev(s, e_.cur), e_.cur);
        edited();
        return true;
    case XKB_KEY_Delete:
        if (read_only) return true;
        if (e_.has_sel()) { e_.seal(); e_.erase_sel(); } else if (e_.cur < s.size()) e_.erase(e_.cur, utf8_next(s, e_.cur));
        edited();
        return true;
    case XKB_KEY_Return: case XKB_KEY_KP_Enter:
        if (submitted) { submitted(); return true; }
        return false;
    case XKB_KEY_Escape:
        // N7: a one-line field passes Escape on (a dialog closes at the first press, as on Windows), even with
        // its prefilled text selected
        return false;
    case XKB_KEY_Tab: case XKB_KEY_ISO_Left_Tab: case XKB_KEY_Up: case XKB_KEY_Down:
    case XKB_KEY_Page_Up: case XKB_KEY_Page_Down:
        return false;
    default: break;
    }
    if (read_only || k.alt || k.super) return false;
    if (k.utf8[0] && uint8_t(k.utf8[0]) >= 0x20 && k.utf8[0] != 0x7F) {
        e_.insert(k.utf8);
        edited();
        return true;
    }
    return false;
}

void TextField::ime_preedit(const std::string &s, int cursor) {
    if (s == e_.preedit && cursor == e_.pre_cur) return;
    if (!s.empty() && e_.has_sel()) { e_.seal(); e_.erase_sel(); }
    e_.preedit = s;
    e_.pre_cur = cursor;
    relay();
    update();
}
void TextField::ime_commit(const std::string &s) {
    if (read_only) return;
    e_.insert(s);
    edited();
}
void TextField::ime_delete(uint32_t before, uint32_t after) {
    if (read_only) return;
    size_t a = e_.cur >= before ? e_.cur - before : 0;
    size_t b = std::min(e_.text.size(), size_t(e_.cur) + after);
    e_.erase(a, b);
    edited();
}

// ---------------------------------------------------------------- TextArea
TextArea::TextArea(std::function<void()> f) : changed(std::move(f)) {}

void TextArea::set_text(const std::string &t) {
    e_.set(t);
    e_.cur = e_.anchor = 0;
    off_ = 0;
    lines_dirty_ = true;
    relayout();
    update();
    if (cursor_moved) cursor_moved();
}

Rect TextArea::inner() const {
    if (!framed) return {rect.x + 4, rect.y + 4, rect.w - 8 - 8, rect.h - 8};
    return {rect.x + 12, rect.y + 8, rect.w - 24 - 6, rect.h - 16};
}

Size TextArea::measure(float avail_w) { (void)avail_w; return {240, 120}; }

void TextArea::arrange() { if (lay_w_ != inner().w) { lines_dirty_ = true; e_.dirty.full = true; } }

void TextArea::set_font_size(float px) {
    if (px == font_size) return;
    font_size = px;
    lines_dirty_ = true;
    e_.dirty.full = true;
    update();
    reveal_caret();
}
void TextArea::set_wrap(bool on) {
    if (on == wrap) return;
    wrap = on;
    hoff_ = 0;
    lines_dirty_ = true;
    e_.dirty.full = true;
    update();
    reveal_caret();
}

// the visual lines of one hard line [a, end): wrapped at word boundaries to the width when `wrap`
// (shaping only to measure)
void TextArea::wrap_line(size_t a, size_t end, std::vector<VLine> &out) {
    const std::string &t = e_.text;
    float s = lay_scale_, w = lay_w_;
    if (!wrap || end - a < 8) { out.push_back({a, end}); return; }
    if (end - a < 4096) {   // fast path: a line that fits is shaped once
        TextLayout l;
        l.set(std::string_view(t.data() + a, end - a), font_size, Weight::Normal, s);
        if (l.width() <= w) { out.push_back({a, end}); return; }
    }
    size_t p = a;
    while (p < end) {
        // the longest prefix [p, lo) that fits; a visual line never holds 4 KB (one very long line, e.g. a
        // minified file, was shaped whole at every step of the search)
        size_t lo = p, hi = std::min(end, p + 4096);
        while (hi < end && (uint8_t(t[hi]) & 0xC0) == 0x80) hi++;
        while (lo < hi) {
            size_t mid = lo + (hi - lo + 1) / 2;
            while (mid < hi && (uint8_t(t[mid]) & 0xC0) == 0x80) mid++;
            TextLayout m;
            m.set(std::string_view(t.data() + p, mid - p), font_size, Weight::Normal, s);
            if (m.width() <= w) lo = mid;
            else hi = utf8_prev(t, mid);
        }
        size_t cut = lo;
        if (cut < end) {
            size_t sp = t.rfind(' ', cut);
            if (sp != std::string::npos && sp > p) cut = sp + 1;
        }
        if (cut <= p) cut = utf8_next(t, p);
        out.push_back({p, cut});
        p = cut;
    }
}

// 0.3.0-13: after an edit only the hard lines it touched are wrapped again; the lines after them move by the
// length difference. Before, every key shaped the whole document again (with wrap on, a 1 MB text took
// hundreds of ms per key).
bool TextArea::rebuild_part() {
    EditCore::Dirty d = e_.dirty;
    if (!d.any || d.full || vl_.empty() || lay_scale_ != scale() || lay_w_ != inner().w) return false;
    const std::string &t = e_.text;
    size_t a = std::min(d.a, t.size()), b = std::min(std::max(d.b, a), t.size());
    size_t ns = 0;
    if (a > 0) { size_t q = t.rfind('\n', a - 1); ns = q == std::string::npos ? 0 : q + 1; }
    size_t ne = t.find('\n', b);
    if (ne == std::string::npos) ne = t.size();
    long old_ne = long(ne) - d.delta;          // the same line end in the text before the edits
    if (old_ne < long(ns)) return false;
    size_t i0 = vline_of(ns);
    if (vl_[i0].a != ns) return false;         // out of step: lay everything out again
    size_t i1 = i0;
    while (i1 < vl_.size() && long(vl_[i1].a) <= old_ne) i1++;
    std::vector<VLine> mid;
    for (size_t p = ns;;) {
        size_t nl = t.find('\n', p);
        size_t end = (nl == std::string::npos || nl > ne) ? ne : nl;
        wrap_line(p, end, mid);
        if (end >= ne) break;
        p = end + 1;
    }
    for (size_t i = i1; i < vl_.size(); i++) {
        vl_[i].a = size_t(long(vl_[i].a) + d.delta);
        vl_[i].b = size_t(long(vl_[i].b) + d.delta);
    }
    vl_.erase(vl_.begin() + long(i0), vl_.begin() + long(i1));
    vl_.insert(vl_.begin() + long(i0), mid.begin(), mid.end());
    cache_.clear();
    e_.dirty = {};
    lines_dirty_ = false;
    return true;
}

void TextArea::rebuild() {
    if (rebuild_part()) return;
    float s = scale();
    Rect in = inner();
    if (wrap && in.w < 20) {
        // no width yet: one visual line per hard line until arrange() gives it one (then it is built again)
        vl_.clear();
        cache_.clear();
        for (size_t a = 0;;) {
            size_t nl = e_.text.find('\n', a);
            vl_.push_back({a, nl == std::string::npos ? e_.text.size() : nl});
            if (nl == std::string::npos) break;
            a = nl + 1;
        }
        lay_w_ = -1;
        lay_scale_ = s;
        return;   // lines_dirty_ stays set
    }
    vl_.clear();
    cache_.clear();
    lay_w_ = in.w;
    lay_scale_ = s;
    TextLayout probe;
    probe.set("Ag", font_size, Weight::Normal, s);
    lh_ = std::ceil(probe.height() * 1.35f);
    const std::string &t = e_.text;
    for (size_t a = 0;;) {
        size_t nl = t.find('\n', a);
        size_t end = nl == std::string::npos ? t.size() : nl;
        wrap_line(a, end, vl_);
        if (nl == std::string::npos) break;
        a = nl + 1;
    }
    if (vl_.empty()) vl_.push_back({0, 0});
    e_.dirty = {};
    lines_dirty_ = false;
}

size_t TextArea::line_start(int line) const {
    size_t p = 0;
    for (int i = 1; i < line; i++) {
        size_t nl = e_.text.find('\n', p);
        if (nl == std::string::npos) break;
        p = nl + 1;
    }
    return p;
}
int TextArea::line_count() const { return int(std::count(e_.text.begin(), e_.text.end(), '\n')) + 1; }

const TextLayout &TextArea::layout_of(size_t i) {
    for (auto &p : cache_) if (p.first == vl_[i].a) return p.second;
    if (cache_.size() > 200) cache_.erase(cache_.begin(), cache_.begin() + 100);
    cache_.emplace_back(vl_[i].a, TextLayout{});
    std::string_view v(e_.text.data() + vl_[i].a, vl_[i].b - vl_[i].a);
    if (!e_.preedit.empty() && e_.cur >= vl_[i].a && e_.cur <= vl_[i].b) {
        std::string tmp(v);
        tmp.insert(e_.cur - vl_[i].a, e_.preedit);
        cache_.back().second.set(tmp, font_size, Weight::Normal, scale());
    } else cache_.back().second.set(v, font_size, Weight::Normal, scale());
    return cache_.back().second;
}

size_t TextArea::vline_of(size_t byte) const {
    size_t lo = 0, hi = vl_.size();
    while (hi - lo > 1) {
        size_t mid = (lo + hi) / 2;
        if (vl_[mid].a <= byte) lo = mid; else hi = mid;
    }
    // the end of a wrapped line belongs to the next one (except the last)
    return lo;
}

size_t TextArea::index_at(float x, float y) {
    if (lines_dirty_) rebuild();
    Rect in = inner();
    long i = long(std::floor((y - in.y + off_) / lh_));
    if (i < 0) return 0;
    if (size_t(i) >= vl_.size()) return e_.text.size();
    const TextLayout &l = layout_of(size_t(i));
    size_t b = vl_[size_t(i)].a + std::min(l.hit(x - in.x + hoff_), vl_[size_t(i)].b - vl_[size_t(i)].a);
    return b;
}

int TextArea::line() const {
    return int(std::count(e_.text.begin(), e_.text.begin() + long(e_.cur), '\n')) + 1;
}
int TextArea::column() const {
    size_t a = e_.text.rfind('\n', e_.cur > 0 ? e_.cur - 1 : 0);
    a = (a == std::string::npos || e_.cur == 0) ? 0 : a + 1;
    if (e_.cur > 0 && e_.text[e_.cur - 1] == '\n') a = e_.cur;
    int n = 1;
    for (size_t i = a; i < e_.cur; i = utf8_next(e_.text, i)) n++;
    return n;
}
void TextArea::go_to(size_t byte, bool sel) {
    e_.cur = std::min(byte, e_.text.size());
    if (!sel) e_.anchor = e_.cur;
    moved();
}
void TextArea::select(size_t a, size_t b) {
    e_.anchor = std::min(a, e_.text.size());
    e_.cur = std::min(b, e_.text.size());
    moved();
}
void TextArea::select_all() { select(0, e_.text.size()); }
void TextArea::replace_selection(const std::string &s) { if (read_only) return; e_.seal(); e_.insert(s); e_.seal(); edited(); }
void TextArea::paste_text(const std::string &s) { replace_selection(s); }
bool TextArea::undo() { if (read_only || !e_.undo()) return false; edited(); return true; }
bool TextArea::redo() { if (read_only || !e_.redo()) return false; edited(); return true; }
void TextArea::copy() { if (e_.has_sel()) Wl::get().set_clipboard(e_.selected()); }
void TextArea::cut() { if (read_only || !e_.has_sel()) return; copy(); e_.seal(); e_.erase_sel(); edited(); }
void TextArea::paste() {
    if (read_only) return;
    Wl::get().paste([this](const std::string &s) { if (!s.empty()) replace_selection(s); });
}

static size_t find_ci(const std::string &h, const std::string &n, size_t from, bool fwd, bool mc) {
    auto low = [](std::string s) { for (auto &c : s) c = char(std::tolower(uint8_t(c))); return s; };
    const std::string hh = mc ? h : low(h), nn = mc ? n : low(n);
    if (fwd) return hh.find(nn, from);
    return from == 0 ? std::string::npos : hh.rfind(nn, from - 1);
}
bool TextArea::find(const std::string &needle, bool fwd, bool mc) {
    if (needle.empty()) return false;
    size_t from = fwd ? e_.sel_b() : e_.sel_a();
    size_t p = find_ci(e_.text, needle, from, fwd, mc);
    if (p == std::string::npos) p = find_ci(e_.text, needle, fwd ? 0 : e_.text.size(), fwd, mc);   // wrap
    if (p == std::string::npos) return false;
    select(p, p + needle.size());
    return true;
}

void TextArea::edited() {
    lines_dirty_ = true;
    want_x_ = -1;
    update();
    reveal_caret();
    if (Window *w = window()) w->ime_update();
    if (changed) changed();
    if (cursor_moved) cursor_moved();
}

void TextArea::moved(bool keep_x) {
    if (!keep_x) want_x_ = -1;
    e_.seal();
    update();
    reveal_caret();
    if (Window *w = window()) w->ime_update();
    if (cursor_moved) cursor_moved();
}

void TextArea::reveal_caret() {
    Rect in = inner();
    // not laid out yet (a tab restored before the window is shown): wrapping at a width of 0 put every character
    // on a line of its own, which took minutes for a 5 MB text. Done at the first paint instead.
    if (rect.w <= 0 || in.w < 20) { reveal_pending_ = true; return; }
    reveal_pending_ = false;
    if (lines_dirty_) rebuild();
    float y = float(vline_of(e_.cur)) * lh_;
    if (y < off_) off_ = y;
    else if (y + lh_ > off_ + in.h) off_ = y + lh_ - in.h;
    off_ = std::clamp(off_, 0.f, std::max(0.f, content_h() - in.h));
    if (wrap) { hoff_ = 0; return; }
    // no wrap: long lines scroll sideways to keep the caret in view
    size_t li = vline_of(e_.cur);
    if (li >= vl_.size()) return;
    float cx = layout_of(li).caret_x(e_.cur - vl_[li].a);
    if (cx < hoff_ + 8) hoff_ = std::max(0.f, cx - in.w / 3);
    else if (cx > hoff_ + in.w - 8) hoff_ = cx - in.w + in.w / 3;
}

void TextArea::paint(Canvas &c, const Rect &dirty) {
    const theme::T &t = theme::get();
    float o = op();
    if (lines_dirty_ || lay_scale_ != c.scale() || lay_w_ != inner().w) rebuild();
    if (reveal_pending_) reveal_caret();
    bool foc = has_focus();
    if (framed) {
        c.round(rect, T::rMd, t.field().with_alpha(o));
        c.border(rect, T::rMd, 1, (foc ? t.accent : hovered() ? t.fieldHoverBorder() : t.fieldBorder()).with_alpha(o));
    }
    Rect in = inner();
    c.push_clip({in.x - 2, in.y, in.w + 4, in.h});
    if (e_.text.empty() && e_.preedit.empty() && !placeholder.empty()) {
        TextLayout p;
        p.set(placeholder, font_size, Weight::Normal, c.scale(), in.w);
        c.text(p, in.x, in.y + (lh_ - p.height()) / 2 + p.ascent(), t.text3().with_alpha(o));
    }
    size_t first = size_t(std::max(0.f, std::floor((std::max(dirty.y, in.y) - in.y + off_) / lh_)));
    size_t last = std::min(vl_.size(), size_t(std::ceil((std::min(dirty.y + dirty.h, in.y + in.h) - in.y + off_) / lh_)) + 1);
    size_t sa = e_.sel_a(), sb = e_.sel_b();
    const float x0 = in.x - hoff_;
    // find matches (sorted): the first one that can reach the first painted line
    size_t mk = 0;
    if (!marks.empty() && first < vl_.size()) {
        size_t from = vl_[first].a;
        mk = size_t(std::lower_bound(marks.begin(), marks.end(), std::pair<size_t, size_t>{from, 0},
                                     [](auto &p, auto &q) { return p.second < q.first; }) - marks.begin());
    }
    for (size_t i = first; i < last; i++) {
        const VLine &v = vl_[i];
        const TextLayout &l = layout_of(i);
        float y = in.y + float(i) * lh_ - off_;
        float bl = y + std::round((lh_ - l.height()) / 2) + l.ascent();
        while (mk < marks.size() && marks[mk].second < v.a) mk++;
        for (size_t m = mk; m < marks.size() && marks[m].first <= v.b; m++) {
            if (marks[m].first == sa && marks[m].second == sb) continue;   // the current match is the selection
            size_t a = std::max(marks[m].first, v.a) - v.a, b = std::min(marks[m].second, v.b) - v.a;
            float xa = l.caret_x(a), xb = l.caret_x(b);
            if (xa > xb) std::swap(xa, xb);
            if (xb > xa) c.round({x0 + xa, y + 1, std::max(2.f, xb - xa), lh_ - 2}, 2, t.accent.with_alpha(o * .30f));
        }
        // (sa <= v.b, not v.b + 1: a selection that starts at the next line drew a sliver at this line's end)
        if (sa != sb && sb >= v.a && sa <= v.b && e_.preedit.empty()) {
            size_t a = std::max(sa, v.a) - v.a, b = std::min(sb, v.b) - v.a;
            float xa = l.caret_x(a), xb = l.caret_x(b);
            if (xa > xb) std::swap(xa, xb);
            if (sb > v.b && v.b < e_.text.size()) xb += 6;   // the selected line break
            if (xb > xa) c.fill({x0 + xa, y, xb - xa, lh_}, t.accent.with_alpha(o * (foc ? .45f : .25f)));
        }
        c.text(l, x0, bl, t.text1().with_alpha(o));
        bool here = e_.cur >= v.a && (e_.cur < v.b || (e_.cur == v.b && (i + 1 == vl_.size() || vl_[i + 1].a > v.b)));
        if (here) {
            size_t off = e_.cur - v.a;
            if (!e_.preedit.empty()) {
                float pa = l.caret_x(off), pb = l.caret_x(off + e_.preedit.size());
                if (pa > pb) std::swap(pa, pb);
                c.fill({x0 + pa, bl + 2, pb - pa, 1}, t.text1().with_alpha(o));
                off += e_.pre_cur >= 0 ? size_t(e_.pre_cur) : e_.preedit.size();
            }
            caret_ = {x0 + l.caret_x(off), y + (lh_ - std::min(lh_, 18.f)) / 2, 1, std::min(lh_, 18.f)};
            if (foc && !read_only) c.fill(caret_, t.text1().with_alpha(o));
        }
    }
    c.pop_clip();
    // the thin DelayUI scroll bar
    float ch = content_h();
    if (ch > in.h + 1) {
        float h = std::max(24.f, (rect.h - 4) * in.h / ch);
        float y = rect.y + 2 + (rect.h - 4 - h) * off_ / std::max(1.f, ch - in.h);
        float th = 3 + 3 * bar_.v();
        Color col = t.dark ? Color::white(.20f) : Color::black(.20f);
        c.round({rect.x + rect.w - 2 - th - (framed ? 2 : 0), y, th, h}, th / 2, col.with_alpha(o * (hovered() ? 1 : .55f)));
    }
}

bool TextArea::on_press(float x, float y, int b) {
    focus();
    if (b == BTN_RIGHT) { edit_menu(this, e_, x, y, read_only, [this] { edited(); }); return true; }
    if (b != BTN_LEFT) return false;
    size_t i = index_at(x, y);
    e_.cur = i;
    if (!mod_active("Shift")) e_.anchor = i;
    selecting_ = true;
    moved();
    return true;
}
void TextArea::on_drag(float x, float y) {
    if (!selecting_) return;
    Rect in = inner();
    // dragging past the edge scrolls
    if (y < in.y) off_ = std::max(0.f, off_ - lh_);
    else if (y > in.y + in.h) off_ = std::min(std::max(0.f, content_h() - in.h), off_ + lh_);
    e_.cur = index_at(x, y);
    update();
    if (cursor_moved) cursor_moved();
}
void TextArea::on_release(float, float, int) { selecting_ = false; if (Window *w = window()) w->ime_update(); }
void TextArea::on_double_click(float x, float y) {
    size_t i = index_at(x, y);
    e_.anchor = word_left(e_.text, i < e_.text.size() ? utf8_next(e_.text, i) : i);
    e_.cur = word_right(e_.text, i);
    selecting_ = false;
    moved();
}
bool TextArea::on_scroll(float dx, float dy) {
    if (zoom_wheel && dy != 0 && mod_active("Control") && zoom_wheel(dy)) return true;
    Rect in = inner();
    if (!wrap) {   // sideways: a horizontal wheel, or Shift + wheel
        float h = dx != 0 ? dx : (mod_active("Shift") ? dy : 0);
        if (h != 0) {
            float n = std::max(0.f, hoff_ + h * 3);
            if (n == hoff_) return false;
            hoff_ = n;
            update();
            return true;
        }
    }
    float mx = std::max(0.f, content_h() - in.h);
    if (mx <= 0) return false;
    float n = std::clamp(off_ + dy * 3, 0.f, mx);
    if (n == off_) return false;
    off_ = n;
    update();
    return true;
}
void TextArea::on_focus(bool on) {
    if (!on && !e_.preedit.empty()) { e_.preedit.clear(); e_.pre_cur = -1; lines_dirty_ = true; }
    update();
}

bool TextArea::on_key(const KeyEvent &k) {
    if (!k.pressed) return false;
    if (lines_dirty_) rebuild();
    std::string &s = e_.text;
    bool sh = k.shift;
    auto move = [&](size_t to, bool keep_x = false) { e_.cur = std::min(to, s.size()); if (!sh) e_.anchor = e_.cur; moved(keep_x); };
    auto vertical = [&](int d) {
        size_t li = vline_of(e_.cur);
        Rect in = inner();
        const TextLayout &l = layout_of(li);
        if (want_x_ < 0) want_x_ = l.caret_x(e_.cur - vl_[li].a);
        long ni = long(li) + d;
        if (ni < 0) { move(0, true); return; }
        if (size_t(ni) >= vl_.size()) { move(s.size(), true); return; }
        float wx = want_x_;
        const TextLayout &nl = layout_of(size_t(ni));
        size_t b = vl_[size_t(ni)].a + std::min(nl.hit(wx), vl_[size_t(ni)].b - vl_[size_t(ni)].a);
        (void)in;
        move(b, true);
        want_x_ = wx;
    };
    if (k.ctrl) {
        switch (k.sym) {
        case XKB_KEY_a: case XKB_KEY_A: select_all(); return true;
        case XKB_KEY_c: case XKB_KEY_C: copy(); return true;
        case XKB_KEY_x: case XKB_KEY_X: cut(); return true;
        case XKB_KEY_v: case XKB_KEY_V: paste(); return true;
        case XKB_KEY_z: case XKB_KEY_Z: if (k.shift) redo(); else undo(); return true;
        case XKB_KEY_y: case XKB_KEY_Y: redo(); return true;
        case XKB_KEY_Left: move(word_left(s, e_.cur)); return true;
        case XKB_KEY_Right: move(word_right(s, e_.cur)); return true;
        case XKB_KEY_Home: move(0); return true;
        case XKB_KEY_End: move(s.size()); return true;
        case XKB_KEY_BackSpace:
            if (read_only) return true;
            if (e_.has_sel()) e_.erase_sel(); else e_.erase(word_left(s, e_.cur), e_.cur);
            edited();
            return true;
        case XKB_KEY_Delete:
            if (read_only) return true;
            if (e_.has_sel()) e_.erase_sel(); else e_.erase(e_.cur, word_right(s, e_.cur));
            edited();
            return true;
        default: return false;   // Ctrl+S, Ctrl+F … are the app's
        }
    }
    switch (k.sym) {
    case XKB_KEY_Left: move(e_.has_sel() && !sh ? e_.sel_a() : utf8_prev(s, e_.cur)); return true;
    case XKB_KEY_Right: move(e_.has_sel() && !sh ? e_.sel_b() : utf8_next(s, e_.cur)); return true;
    case XKB_KEY_Up: vertical(-1); return true;
    case XKB_KEY_Down: vertical(1); return true;
    case XKB_KEY_Page_Up: vertical(-std::max(1, int(inner().h / lh_) - 1)); return true;
    case XKB_KEY_Page_Down: vertical(std::max(1, int(inner().h / lh_) - 1)); return true;
    case XKB_KEY_Home: case XKB_KEY_KP_Home: move(vl_[vline_of(e_.cur)].a); return true;
    case XKB_KEY_End: case XKB_KEY_KP_End: {
        size_t li = vline_of(e_.cur);
        size_t b = vl_[li].b;
        // a wrapped line ends before its trailing space
        if (li + 1 < vl_.size() && vl_[li + 1].a == b && b > vl_[li].a && s[b - 1] == ' ') b--;
        move(b);
        return true;
    }
    case XKB_KEY_BackSpace:
        if (read_only) return true;
        if (e_.has_sel()) { e_.seal(); e_.erase_sel(); } else if (e_.cur > 0) e_.erase(utf8_prev(s, e_.cur), e_.cur);
        edited();
        return true;
    case XKB_KEY_Delete:
        if (read_only) return true;
        if (e_.has_sel()) { e_.seal(); e_.erase_sel(); } else if (e_.cur < s.size()) e_.erase(e_.cur, utf8_next(s, e_.cur));
        edited();
        return true;
    case XKB_KEY_Return: case XKB_KEY_KP_Enter:
        if (read_only) return true;
        e_.insert("\n");
        edited();
        return true;
    case XKB_KEY_Tab:
        if (read_only || k.alt) return false;
        e_.insert("\t");
        edited();
        return true;
    case XKB_KEY_Escape:
        if (e_.has_sel()) { e_.anchor = e_.cur; update(); return true; }
        return false;
    default: break;
    }
    if (read_only || k.alt || k.super) return false;
    if (k.utf8[0] && uint8_t(k.utf8[0]) >= 0x20 && k.utf8[0] != 0x7F) {
        e_.insert(k.utf8);
        edited();
        return true;
    }
    return false;
}

const std::string &TextArea::surrounding() const {
    // the current hard line (the input method looks at the words around the caret)
    size_t a = e_.cur == 0 ? 0 : e_.text.rfind('\n', e_.cur - 1);
    a = a == std::string::npos ? 0 : (e_.cur == 0 ? 0 : a + 1);
    size_t b = e_.text.find('\n', e_.cur);
    if (b == std::string::npos) b = e_.text.size();
    sur_ = e_.text.substr(a, b - a);
    return sur_;
}
size_t TextArea::surrounding_cursor() const {
    size_t a = e_.cur == 0 ? 0 : e_.text.rfind('\n', e_.cur - 1);
    a = a == std::string::npos ? 0 : (e_.cur == 0 ? 0 : a + 1);
    return e_.cur - a;
}
void TextArea::ime_preedit(const std::string &s, int cursor) {
    if (s == e_.preedit && cursor == e_.pre_cur) return;
    if (!s.empty() && e_.has_sel()) { e_.seal(); e_.erase_sel(); }
    e_.preedit = s;
    e_.pre_cur = cursor;
    cache_.clear();
    update();
}
void TextArea::ime_commit(const std::string &s) {
    if (read_only) return;
    e_.insert(s);
    edited();
}
void TextArea::ime_delete(uint32_t before, uint32_t after) {
    if (read_only) return;
    size_t a = e_.cur >= before ? e_.cur - before : 0;
    size_t b = std::min(e_.text.size(), size_t(e_.cur) + after);
    e_.erase(a, b);
    edited();
}

} // namespace ds::ui
