// 하는 일: libdelayui 글자 입력. 한 줄(TextField, DelayUI TField 모양)과 여러 줄(TextArea, 메모장 같은 편집기).
//          선택, 단어 이동, 복사/잘라내기/붙여넣기(시스템 클립보드), 되돌리기/다시 실행, 입력기(fcitx5,
//          text-input-v3: 한글 조합 중 글자에 밑줄), 마우스로 선택. 여러 줄은 보이는 줄만 배치해요.
// 부르는 곳: libdelayui 를 쓰는 앱, ui/window.cpp (입력기 연결).
#pragma once
#include <functional>
#include <string>
#include <vector>
#include "ui/widget.h"

namespace ds::ui {

// What the window's input method connection needs from the focused editor
class Editable : public Widget {
public:
    bool focusable() const override { return enabled; }
    Editable *as_editable() override { return this; }
    uint32_t cursor_shape() const override { return 9; }   // text (I-beam)
    virtual const std::string &surrounding() const = 0;   // the text the IME may look at (the current line)
    virtual size_t surrounding_cursor() const = 0;
    virtual Rect caret() const = 0;                       // window coords
    virtual void ime_preedit(const std::string &s, int cursor) = 0;
    virtual void ime_commit(const std::string &s) = 0;
    virtual void ime_delete(uint32_t before, uint32_t after) = 0;
    bool read_only = false;
    int purpose = 0;                                      // zwp_text_input_v3 content purpose (0 normal, 8 password …)
};

// shared editing state: one string, cursor/anchor in bytes, undo
class EditCore {
public:
    std::string text;
    size_t cur = 0, anchor = 0;
    std::string preedit;
    int pre_cur = -1;
    bool has_sel() const { return cur != anchor; }
    size_t sel_a() const { return std::min(cur, anchor); }
    size_t sel_b() const { return std::max(cur, anchor); }
    std::string selected() const { return text.substr(sel_a(), sel_b() - sel_a()); }
    void insert(const std::string &s);       // replaces the selection; undoable
    void erase(size_t a, size_t b);          // undoable
    void erase_sel() { if (has_sel()) erase(sel_a(), sel_b()); }
    void set(const std::string &s);          // resets undo
    bool undo();
    bool redo();
    void seal() { seal_ = true; }            // the next edit starts a new undo step
    bool can_undo() const { return !undo_.empty(); }
    bool can_redo() const { return !redo_.empty(); }
    // 0.3.0-13: what changed since the editor last laid its lines out (TextArea re-wraps only those lines)
    struct Dirty { bool any = false, full = false; size_t a = 0, b = 0; long delta = 0; } dirty;
    void note(size_t at, size_t removed, size_t added);
private:
    struct Step { size_t at; std::string removed, added; size_t cur_before, cur_after; };
    std::vector<Step> undo_, redo_;
    bool seal_ = true;
    void push(Step s);
};
size_t utf8_prev(const std::string &s, size_t i);
size_t utf8_next(const std::string &s, size_t i);
size_t word_left(const std::string &s, size_t i);
size_t word_right(const std::string &s, size_t i);

// TField: 30 px pill field (accent border when focused), optional glyph, clear button, placeholder
class TextField : public Editable {
public:
    explicit TextField(std::string placeholder = {}, std::function<void(const std::string &)> changed = {});
    const std::string &text() const { return e_.text; }
    void set_text(const std::string &t);
    void select_all();
    void paste_text(const std::string &s);   // as if pasted (line breaks become spaces)
    std::string placeholder;
    std::string glyph;                         // TField iconName
    bool glyph_right = false, clearable = false, underline = false, password = false;
    float radius = -1;                         // -1 = pill
    std::function<void(const std::string &)> changed;   // text changed (typing, paste, IME commit)
    std::function<void()> submitted;           // Enter
    std::function<void()> cleared;
    // Widget
    Size measure(float avail_w) override;
    void paint(Canvas &c, const Rect &dirty) override;
    void on_hover(bool) override { update(); }
    void on_move(float, float) override { if (clearable && !e_.text.empty()) update(clear_rect()); }
    bool on_press(float x, float y, int b) override;
    void on_drag(float x, float y) override;
    void on_double_click(float x, float y) override;
    bool on_key(const KeyEvent &e) override;
    void on_focus(bool on) override;
    // Editable
    const std::string &surrounding() const override { return e_.text; }
    size_t surrounding_cursor() const override { return e_.cur; }
    Rect caret() const override { return caret_; }
    void ime_preedit(const std::string &s, int cursor) override;
    void ime_commit(const std::string &s) override;
    void ime_delete(uint32_t before, uint32_t after) override;
private:
    EditCore e_;
    std::string display_;
    TextLayout lay_;
    float lay_scale_ = 0, scroll_ = 0;
    Rect caret_{};
    Text ph_;
    void relay();
    void edited();
    Rect text_box() const;
    Rect clear_rect() const;
    size_t index_at(float x) const;
};

// Multi-line editor (Notepad, Settings text boxes). Lines wrap at the width when `wrap` is on; only the lines
// on screen are shaped. Monospace with `mono`.
class TextArea : public Editable {
public:
    explicit TextArea(std::function<void()> changed = {});
    const std::string &text() const { return e_.text; }
    void set_text(const std::string &t);       // resets undo
    std::string placeholder;
    bool wrap = true, mono = false, framed = true;   // framed: TField look (radius 16)
    float font_size = 13;
    void set_font_size(float px);             // 0.3.0-13: zoom (re-wraps)
    void set_wrap(bool on);                   // 0.3.0-13: off = long lines scroll sideways
    bool can_undo() const { return e_.can_undo(); }
    bool can_redo() const { return e_.can_redo(); }
    bool has_selection() const { return e_.has_sel(); }
    std::string selected() const { return e_.selected(); }
    size_t line_start(int line) const;        // byte offset of a 1-based hard line (clamped)
    int line_count() const;
    // other find matches, drawn as soft accent boxes (byte ranges; the current one is the selection)
    std::vector<std::pair<size_t, size_t>> marks;
    void set_marks(std::vector<std::pair<size_t, size_t>> m) { marks = std::move(m); update(); }
    std::function<void()> changed;
    std::function<void()> cursor_moved;       // status bars (line:column)
    std::function<bool(float dy)> zoom_wheel; // Ctrl + wheel (Notepad zoom); true = taken
    // caret position as line / column (1-based, columns in characters)
    int line() const;
    int column() const;
    void go_to(size_t byte, bool select = false);
    void select_all();
    size_t cursor() const { return e_.cur; }
    size_t anchor() const { return e_.anchor; }
    void select(size_t a, size_t b);
    void replace_selection(const std::string &s);
    void paste_text(const std::string &s);
    bool undo();
    bool redo();
    void copy();
    void cut();
    void paste();
    // find: the next match after the caret (wraps); true when found and selected
    bool find(const std::string &needle, bool forward = true, bool match_case = false);
    // Widget
    Size measure(float avail_w) override;
    void arrange() override;
    void paint(Canvas &c, const Rect &dirty) override;
    bool clips() const override { return true; }
    void on_hover(bool) override { update(); }
    bool on_press(float x, float y, int b) override;
    void on_drag(float x, float y) override;
    void on_release(float, float, int) override;
    void on_double_click(float x, float y) override;
    bool on_scroll(float dx, float dy) override;
    bool on_key(const KeyEvent &e) override;
    void on_focus(bool on) override;
    void on_theme() override { lines_dirty_ = true; e_.dirty.full = true; }
    // Editable
    const std::string &surrounding() const override;
    size_t surrounding_cursor() const override;
    Rect caret() const override { return caret_; }
    void ime_preedit(const std::string &s, int cursor) override;
    void ime_commit(const std::string &s) override;
    void ime_delete(uint32_t before, uint32_t after) override;
private:
    struct VLine { size_t a, b; };             // byte range of one visual line (b excludes the '\n')
    EditCore e_;
    std::vector<VLine> vl_;                    // visual lines (all of them; shaping happens only for visible ones)
    std::vector<std::pair<size_t, TextLayout>> cache_;   // visual line start -> layout, for the lines on screen
    float lh_ = 18, off_ = 0, hoff_ = 0, want_x_ = -1, lay_scale_ = 0, lay_w_ = -1;
    bool lines_dirty_ = true, selecting_ = false, reveal_pending_ = false;
    Rect caret_{};
    mutable std::string sur_;
    Anim bar_;
    void rebuild();
    void wrap_line(size_t a, size_t end, std::vector<VLine> &out);
    bool rebuild_part();
    const TextLayout &layout_of(size_t i);
    size_t vline_of(size_t byte) const;
    size_t index_at(float x, float y);
    Rect inner() const;
    void edited();
    void moved(bool keep_x = false);
    void reveal_caret();
    float content_h() const { return float(vl_.size()) * lh_ + 8; }
};

} // namespace ds::ui
