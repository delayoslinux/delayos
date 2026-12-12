// 하는 일: field.h 구현.
#include "search/field.h"
#include "search/clip.h"
#include "search/kit.h"
#include <algorithm>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ds {
namespace {
bool is_word(uint32_t cp) { return cp >= 0x80 || isalnum(int(cp)) || cp == '_'; }
size_t word_left(std::string_view s, size_t i) {
    while (i > 0) { size_t p = kit::utf8_prev(s, i); size_t k = p; if (is_word(kit::utf8_decode(s, k))) break; i = p; }
    while (i > 0) { size_t p = kit::utf8_prev(s, i); size_t k = p; if (!is_word(kit::utf8_decode(s, k))) break; i = p; }
    return i;
}
size_t word_right(std::string_view s, size_t i) {
    while (i < s.size()) { size_t k = i; if (is_word(kit::utf8_decode(s, k))) break; i = k; }
    while (i < s.size()) { size_t k = i; if (!is_word(kit::utf8_decode(s, k))) break; i = k; }
    return i;
}
}

void TextField::update(bool text_changed) {
    std::string d = text_;
    if (!preedit_.empty()) d.insert(std::min(cur_, d.size()), preedit_);
    bool dchanged = d != display_;
    display_ = std::move(d);
    lay_.set(display_, size_, Weight::Normal, scale_);
    if ((text_changed || dchanged) && changed) changed();
    else if (moved) moved();
}

void TextField::set_text(std::string_view s) {
    text_.assign(s);
    preedit_.clear();
    pre_cur_ = -1;
    cur_ = anchor_ = text_.size();
    scroll_ = 0;
    update(true);
}

void TextField::erase_sel() {
    size_t a = std::min(cur_, anchor_), b = std::max(cur_, anchor_);
    text_.erase(a, b - a);
    cur_ = anchor_ = a;
}

void TextField::insert(std::string_view s) {
    if (read_only) return;
    // a pasted line break ends the line (one-line field)
    std::string t(s.substr(0, s.find_first_of("\r\n")));
    erase_sel();
    text_.insert(cur_, t);
    cur_ += t.size();
    anchor_ = cur_;
    update(true);
}

void TextField::set_preedit(std::string_view s, int cursor_byte) {
    if (!s.empty() && has_sel()) erase_sel();
    preedit_.assign(s);
    pre_cur_ = cursor_byte;
    update(false);
}

void TextField::delete_surrounding(uint32_t before, uint32_t after) {
    size_t a = cur_ >= before ? cur_ - before : 0;
    size_t b = std::min(text_.size(), size_t(cur_) + after);
    text_.erase(a, b - a);
    cur_ = anchor_ = a;
    update(true);
}

bool TextField::key(const KeyEvent &e) {
    if (!e.pressed) return false;
    const xkb_keysym_t k = e.sym;
    bool moved_only = false;
    size_t old_cur = cur_, old_anchor = anchor_;
    std::string before = text_;
    auto move = [&](size_t to) {
        cur_ = to;
        if (!e.shift) anchor_ = to;
        moved_only = true;
    };
    if (e.ctrl && !e.alt) {
        switch (k) {
        case XKB_KEY_a: case XKB_KEY_A: anchor_ = 0; cur_ = text_.size(); moved_only = true; break;
        case XKB_KEY_c: case XKB_KEY_C:
            if (has_sel()) { size_t a = std::min(cur_, anchor_); kit::copy_text(std::string_view(text_).substr(a, std::max(cur_, anchor_) - a)); }
            return true;
        case XKB_KEY_x: case XKB_KEY_X:
            if (has_sel() && !read_only) { size_t a = std::min(cur_, anchor_); kit::copy_text(std::string_view(text_).substr(a, std::max(cur_, anchor_) - a)); erase_sel(); }
            break;
        case XKB_KEY_v: case XKB_KEY_V:
            // the newest history entry is the current clipboard (we see every copy through data-control)
            if (clip::available() && !clip::history().empty()) insert(clip::history()[0].text);
            return true;
        case XKB_KEY_BackSpace: if (!read_only) { if (!has_sel()) anchor_ = word_left(text_, cur_); erase_sel(); } break;
        case XKB_KEY_Delete: if (!read_only) { if (!has_sel()) anchor_ = word_right(text_, cur_); erase_sel(); } break;
        case XKB_KEY_Left: move(word_left(text_, cur_)); break;
        case XKB_KEY_Right: move(word_right(text_, cur_)); break;
        case XKB_KEY_u: case XKB_KEY_U: if (!read_only) { text_.erase(0, cur_); cur_ = anchor_ = 0; } break;
        default: return false;
        }
    } else {
        switch (k) {
        case XKB_KEY_BackSpace:
            if (read_only) return true;
            if (has_sel()) erase_sel();
            else if (cur_ > 0) { size_t p = kit::utf8_prev(text_, cur_); text_.erase(p, cur_ - p); cur_ = anchor_ = p; }
            break;
        case XKB_KEY_Delete:
        case XKB_KEY_KP_Delete:
            if (read_only) return true;
            if (has_sel()) erase_sel();
            else if (cur_ < text_.size()) text_.erase(cur_, kit::utf8_next(text_, cur_) - cur_);
            break;
        case XKB_KEY_Left: case XKB_KEY_KP_Left:
            if (has_sel() && !e.shift) move(std::min(cur_, anchor_)); else move(kit::utf8_prev(text_, cur_));
            break;
        case XKB_KEY_Right: case XKB_KEY_KP_Right:
            if (has_sel() && !e.shift) move(std::max(cur_, anchor_)); else move(kit::utf8_next(text_, cur_));
            break;
        case XKB_KEY_Home: case XKB_KEY_KP_Home: move(0); break;
        case XKB_KEY_End: case XKB_KEY_KP_End: move(text_.size()); break;
        default:
            if (e.alt || e.super || !e.utf8[0] || uint8_t(e.utf8[0]) < 0x20 || e.utf8[0] == 0x7F) return false;
            insert(e.utf8);
            return true;
        }
    }
    if (text_ != before) { scroll_ = scroll_; update(true); }
    else if (moved_only || cur_ != old_cur || anchor_ != old_anchor) update(false);
    return true;
}

void TextField::layout(float size, float scale) {
    if (size == size_ && scale == scale_ && lay_.same(display_, size_, Weight::Normal, scale_)) return;
    size_ = size;
    scale_ = scale;
    lay_.set(display_, size_, Weight::Normal, scale_);
}

void TextField::paint(Canvas &c, const Rect &box, const Rect &dirty, Color col, Color ph_col, Color sel,
                      const TextLayout *placeholder, bool center) {
    float base = box.y + box.h / 2.f + (lay_.ascent() > 0 ? (lay_.ascent() - lay_.descent()) / 2.f : size_ * .36f);
    // caret position (bytes of the display string)
    size_t caret_b = cur_ + (pre_cur_ >= 0 && !preedit_.empty() ? size_t(pre_cur_) : preedit_.size());
    float cx = display_.empty() ? 0 : lay_.caret_x(caret_b);
    float tw = lay_.width();
    float x0 = box.x;
    if (center) x0 = box.x + std::max(0.f, (box.w - tw) / 2.f);
    // keep the caret in view
    if (cx - scroll_ > box.w - 2) scroll_ = cx - box.w + 2;
    if (cx - scroll_ < 0) scroll_ = cx;
    if (tw - scroll_ < box.w - 2) scroll_ = std::max(0.f, tw - box.w + 2);
    float x = x0 - scroll_;

    pixman_region32_t r;
    float ix = std::max(box.x, dirty.x), iy = std::max(box.y, dirty.y);
    float ix2 = std::min(box.x + box.w, dirty.x + dirty.w), iy2 = std::min(box.y + box.h, dirty.y + dirty.h);
    if (ix2 <= ix || iy2 <= iy) { caret_ = Rect{x + cx, box.y + 4, 1, box.h - 8}; return; }
    pixman_region32_init_rect(&r, c.px(ix), c.px(iy), unsigned(c.px(ix2) - c.px(ix)), unsigned(c.px(iy2) - c.px(iy)));
    c.clip(&r);
    if (display_.empty()) {
        if (placeholder) c.text(*placeholder, center ? box.x + (box.w - placeholder->width()) / 2.f : box.x, base, ph_col);
    } else {
        if (has_sel()) {
            float a = lay_.caret_x(std::min(cur_, anchor_)), b = lay_.caret_x(std::max(cur_, anchor_));
            if (a > b) std::swap(a, b);
            c.fill(Rect{x + a, box.y + box.h / 2.f - size_ * .7f, b - a, size_ * 1.4f}, sel);
        }
        c.text(lay_, x, base, col);
        if (!preedit_.empty()) {
            float a = lay_.caret_x(cur_), b = lay_.caret_x(cur_ + preedit_.size());
            if (a > b) std::swap(a, b);
            c.fill(Rect{x + a, base + 2, b - a, 1}, col);
        }
    }
    if (focused && !read_only) c.fill(Rect{x + cx, box.y + box.h / 2.f - size_ * .62f, 1, size_ * 1.24f}, col);
    pixman_region32_fini(&r);
    pixman_region32_t d;
    pixman_region32_init_rect(&d, c.px(dirty.x), c.px(dirty.y), unsigned(c.px(dirty.x + dirty.w) - c.px(dirty.x)),
                              unsigned(c.px(dirty.y + dirty.h) - c.px(dirty.y)));
    c.clip(&d);
    pixman_region32_fini(&d);
    caret_ = Rect{x + cx, box.y + 4, 1, box.h - 8};
}

} // namespace ds
