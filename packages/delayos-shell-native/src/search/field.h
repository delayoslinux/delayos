// 하는 일: 한 줄 입력 칸 (시작/검색/이모지/모든 앱 검색). 글자 편집, 커서, 선택, 붙여넣기, 입력기 조합 글자(preedit)를 다뤄요.
//          커서는 깜빡이지 않아요 (깜빡임은 0.5 초마다 깨어나는 타이머라서, 유휴 깨어남 0 규칙에 맞춰 늘 켜 둬요).
// 부르는 곳: start/start.cpp, start/allapps.cpp, start/clipemoji.cpp, search/commandbar.cpp, search/ime.cpp.
#pragma once
#include <algorithm>
#include <functional>
#include <string>
#include "gfx/canvas.h"
#include "gfx/text.h"
#include "wl/wl.h"

namespace ds {

class TextField {
public:
    // text the search uses: the typed text with the composing syllable in place (ST-10, AA-24, CE-26)
    const std::string &display() const { return display_; }
    const std::string &text() const { return text_; }
    const std::string &preedit() const { return preedit_; }
    bool empty() const { return text_.empty() && preedit_.empty(); }
    void set_text(std::string_view s);           // cursor at the end, no selection, preedit dropped
    void clear() { set_text({}); }
    // selection from byte a to byte b (the caret at b): the desktop's rename selects the name without its extension
    void select_range(size_t a, size_t b) { anchor_ = std::min(a, text_.size()); cur_ = std::min(b, text_.size()); update(false); }
    void insert(std::string_view s);              // replaces the selection
    bool key(const KeyEvent &e);                  // editing keys; true when used
    bool read_only = false;                       // CB-16: own Hangul composition (IME detached)
    bool focused = true;                          // draws the caret only when focused
    std::function<void()> changed;                // display() changed
    std::function<void()> moved;                  // caret or selection moved (redraw only)

    // --- IME (search/ime.cpp)
    void set_preedit(std::string_view s, int cursor_byte);
    void delete_surrounding(uint32_t before, uint32_t after);
    size_t cursor() const { return cur_; }
    // caret rectangle in surface coordinates from the last paint (the IME candidate window goes there)
    Rect caret_rect() const { return caret_; }

    // --- drawing: box = the text area; placeholder shown when empty
    void layout(float size, float scale);         // call from resized()/when the text changes
    void paint(Canvas &c, const Rect &box, const Rect &dirty, Color text, Color placeholder_col, Color selection,
               const TextLayout *placeholder, bool center = false);

private:
    std::string text_, preedit_, display_;
    size_t cur_ = 0, anchor_ = 0;
    int pre_cur_ = -1;
    TextLayout lay_;
    float size_ = 13, scale_ = 1, scroll_ = 0;
    Rect caret_{};
    void update(bool text_changed);
    void erase_sel();
    bool has_sel() const { return cur_ != anchor_; }
};

} // namespace ds
