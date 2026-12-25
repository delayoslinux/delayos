// 하는 일: 캡처 도구의 C++ 판 delay-snip-native 예요. 파이썬 판(snip/main.py + qml/Main.qml·Cropper.qml)과 같아요:
//   delay-snip          오버레이로 영역 고르기 → 편집 창 (클립보드 복사 + 사진 › 스크린샷 자동 저장)
//   delay-snip --app    빈 편집 창 ("새 캡처")
//   delay-snip --full   전체 화면을 바로 찍어요
//   편집 창: ← · 새 캡처 · 모드 · 지연 | 볼펜 형광펜 지우개 자르기 | 실행 취소/다시 실행 · 축소 % 확대 · 복사 저장 ···
// 부르는 곳: /usr/bin/delay-snip (설치돼 있으면 여기로 exec; DELAY_APPS_PY=1 이면 파이썬 판), 단축키 Win+Shift+S / Print.
#include "backend.h"
#include "overlay.h"
#include "../common/syskit.h"
#include "../common/uikit.h"
#include "core/loop.h"
#include "core/proc.h"
#include "gfx/text.h"
#include "ui/app.h"
#include "ui/controls.h"
#include "ui/portal.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "wl/wl.h"
#include <algorithm>
#include <cmath>
#include <xkbcommon/xkbcommon-keysyms.h>

using namespace ds;
using namespace ds::ui;

namespace {
using snip::Img;
using snip::Stroke;

class DocView;

struct Editor {
    std::string start_mode = "snip";        // snip | app | full
    Window *w = nullptr;
    DocView *doc = nullptr;
    Img image;
    std::string snip_mode = "rect";
    int delay = 0;
    std::string tool = "pen";
    Color pen{};
    bool pen_accent = true;
    float zoom = 1;
    std::vector<Stroke> strokes, redo_stack;
    bool has_crop = false;
    float crop[4] = {0, 0, 0, 0};
    bool busy = false, full_after = false;
    std::string last_saved;
    snip::Overlay overlay;
    // toolbar parts that follow the state
    IconButton *back = nullptr, *undo_b = nullptr, *redo_b = nullptr;
    std::vector<IconButton *> tiles;
    Box *right = nullptr;
    Label *zoom_l = nullptr;
    Button *more = nullptr;

    Color pen_color() const { return pen_accent ? theme::get().accent : pen; }
    void refresh();
    void new_snip();
    void load(Img img);
    void publish(Img img);
    void fit();
    void set_zoom(float z);
    void copy_out();
    void save_as();
    // A crop is a step of the history like a stroke: a "__crop__" entry (pts[0] = the offset) whose picture before
    // (undo) or after (redo) waits in crop_undo / crop_redo; the ink moves with the picture
    std::vector<Img> crop_undo, crop_redo;
    static bool is_crop(const Stroke &s) { return s.tool == "__crop__"; }
    void shift_ink(float dx, float dy) { for (auto &s : strokes) if (!is_crop(s)) for (auto &p : s.pts) { p.x += dx; p.y += dy; } }
    void forget_redo() { redo_stack.clear(); crop_redo.clear(); }
    std::vector<Stroke> ink() const { std::vector<Stroke> v; for (auto &s : strokes) if (!is_crop(s)) v.push_back(s); return v; }
    void crop_to(float x, float y, float w, float h);
    void undo() {
        if (strokes.empty()) return;
        Stroke s = strokes.back(); strokes.pop_back();
        if (is_crop(s) && !crop_undo.empty()) { crop_redo.push_back(image); image = crop_undo.back(); crop_undo.pop_back(); shift_ink(s.pts[0].x, s.pts[0].y); fit(); }
        redo_stack.push_back(s); refresh();
    }
    void redo() {
        if (redo_stack.empty()) return;
        Stroke s = redo_stack.back(); redo_stack.pop_back();
        if (is_crop(s) && !crop_redo.empty()) { crop_undo.push_back(image); image = crop_redo.back(); crop_redo.pop_back(); shift_ink(-s.pts[0].x, -s.pts[0].y); fit(); }
        strokes.push_back(s); refresh();
    }
    void set_tool(const std::string &t);
    void more_menu();
    bool key(const KeyEvent &e);
    void quit() { snip::on_quit(); Loop::get().after(30, [] { app::quit(0); }); }
};
Editor E;

// ---------------------------------------------------------------- the canvas: picture, ink, crop, empty state
class DocView : public Widget {
public:
    float offx = 0, offy = 0;
    Stroke live;
    bool drawing = false, panning = false;
    float px_ = 0, py_ = 0;
    // crop tool (doc-local logical px)
    float cx = 0, cy = 0, cw = 0, ch = 0;
    int drag_h = -1;                         // 0..3 corner, 4 = move, -1 none
    float dpx = 0, dpy = 0;
    Button *crop_cancel, *crop_apply, *empty_btn;
    pixman_image_t *scaled = nullptr;
    Img scaled_of;
    float scaled_zoom = 0, scaled_scale = 0;
    pixman_image_t *grad = nullptr;
    Color grad_of{};
    float grad_scale = 0;
    TextLayout t1, t2;

    DocView() {
        crop_cancel = add<Button>(sk::tr("취소"), [this] { E.set_tool(""); });
        crop_cancel->fixed_h = 28;
        crop_apply = add<Button>(sk::tr("적용"), [this] { apply_crop(); });
        crop_apply->variant = Button::Accent;
        crop_apply->glyph = "check";
        crop_apply->fixed_h = 28;
        empty_btn = add<Button>(sk::tr("새 캡처"), [] { E.new_snip(); });
        empty_btn->variant = Button::Accent;
        empty_btn->glyph = "plus";
    }
    ~DocView() override { if (scaled) pixman_image_unref(scaled); if (grad) pixman_image_unref(grad); }

    float dw() const { return E.image ? E.image->w() * E.zoom : 0; }
    float dh() const { return E.image ? E.image->h() * E.zoom : 0; }
    float cont_w() const { return std::max(rect.w, dw() + 48); }
    float cont_h() const { return std::max(rect.h, dh() + 48); }
    // the picture's top left in window coords
    float docx() const { return rect.x + std::max(24.f, (cont_w() - dw()) / 2) - offx; }
    float docy() const { return rect.y + std::max(24.f, (cont_h() - dh()) / 2) - offy; }
    void clamp_off() {
        offx = std::clamp(offx, 0.f, std::max(0.f, cont_w() - rect.w));
        offy = std::clamp(offy, 0.f, std::max(0.f, cont_h() - rect.h));
    }

    void begin_crop() {
        if (E.has_crop) { cx = E.crop[0] * E.zoom; cy = E.crop[1] * E.zoom; cw = E.crop[2] * E.zoom; ch = E.crop[3] * E.zoom; }
        else { cx = 0; cy = 0; cw = dw(); ch = dh(); }
        arrange(); update();
    }
    void apply_crop() {
        float z = E.zoom;
        bool whole = cx <= 1 && cy <= 1 && cw >= dw() - 1 && ch >= dh() - 1;
        E.set_tool("");
        if (!whole) E.crop_to(std::round(cx / z), std::round(cy / z), std::round(cw / z), std::round(ch / z));
    }

    void arrange() override {
        clamp_off();
        bool crop = E.image && E.tool == "crop";
        crop_cancel->visible = crop_apply->visible = crop;
        if (crop) {
            Size a = preferred(crop_cancel, 200), b = preferred(crop_apply, 200);
            float rw = a.w + 6 + b.w, rh = 28;
            float x = std::min(dw() - rw, std::max(0.f, cx + cw - rw)), y = std::min(dh() - rh - 4, cy + ch + 10);
            crop_cancel->place({docx() + x, docy() + y, a.w, rh});
            crop_apply->place({docx() + x + a.w + 6, docy() + y, b.w, rh});
        }
        empty_btn->visible = !E.image;
        if (!E.image) {
            Size s = preferred(empty_btn, 300);
            float tot = 72 + 12 + 24 + 12 + 18 + 12 + 4 + 12 + s.h;
            float y = rect.y + std::round((rect.h - tot) / 2) + tot - s.h;
            empty_btn->place({rect.x + std::round((rect.w - s.w) / 2), y, s.w, s.h});
        }
    }

    void paint(Canvas &c, const Rect &dirty) override {
        auto &t = theme::get();
        c.fill(rect, t.dark ? Color::rgb(0x090B10) : Color::rgb(0xE9EAEE));
        c.push_clip(rect);
        if (E.image) paint_doc(c, t);
        else paint_empty(c, t);
        paint_children(c, dirty);
        // thin scroll bars while the picture is larger than the view
        if (E.image) {
            Color bc = t.dark ? Color::white(.25f) : Color::black(.25f);
            if (cont_w() > rect.w + .5f) {
                float len = rect.w * rect.w / cont_w(), x = rect.x + offx / (cont_w() - rect.w) * (rect.w - len);
                c.round({x, rect.y + rect.h - 6, len, 4}, 2, bc);
            }
            if (cont_h() > rect.h + .5f) {
                float len = rect.h * rect.h / cont_h(), y = rect.y + offy / (cont_h() - rect.h) * (rect.h - len);
                c.round({rect.x + rect.w - 6, y, 4, len}, 2, bc);
            }
        }
        c.pop_clip();
    }
    void paint_doc(Canvas &c, const theme::T &t) {
        float x = docx(), y = docy(), s = c.scale();
        int W = int(std::lround(dw() * s)), H = int(std::lround(dh() * s));
        if (!scaled || scaled_of != E.image || scaled_zoom != E.zoom || scaled_scale != s) {
            if (scaled) pixman_image_unref(scaled);
            scaled = pixman_image_create_bits(PIXMAN_a8r8g8b8, std::max(1, W), std::max(1, H), nullptr, std::max(1, W) * 4);
            double f = double(E.image->w()) / std::max(1, W);
            pixman_transform_t tr;
            pixman_transform_init_scale(&tr, pixman_double_to_fixed(f), pixman_double_to_fixed(double(E.image->h()) / std::max(1, H)));
            pixman_image_set_transform(E.image->img, &tr);
            // mipmap below 75 %: the GOOD filter averages the pixels it skips
            pixman_image_set_filter(E.image->img, std::abs(f - 1) < 1e-6 ? PIXMAN_FILTER_NEAREST : E.zoom < .75f ? PIXMAN_FILTER_GOOD : PIXMAN_FILTER_BILINEAR, nullptr, 0);
            pixman_image_composite32(PIXMAN_OP_SRC, E.image->img, nullptr, scaled, 0, 0, 0, 0, 0, 0, W, H);
            pixman_image_set_transform(E.image->img, nullptr);
            pixman_image_set_filter(E.image->img, PIXMAN_FILTER_NEAREST, nullptr, 0);
            scaled_of = E.image; scaled_zoom = E.zoom; scaled_scale = s;
        }
        c.image(scaled, std::round(x * s) / s, std::round(y * s) / s);
        // ink (on screen the highlighter is plain alpha, as the QML Canvas)
        auto draw = [&](const Stroke &st) {
            if (st.pts.empty()) return;
            std::vector<Pt> p;
            p.reserve(st.pts.size() + 1);
            for (auto &q : st.pts) p.push_back({x + q.x * E.zoom, y + q.y * E.zoom});
            if (p.size() == 1) p.push_back({p[0].x + .1f * E.zoom, p[0].y});
            bool hl = st.tool == "highlighter";
            c.stroke(p, st.width * E.zoom, hl ? st.color.with_alpha(.4f) : st.color, hl ? Cap::Square : Cap::Round);
        };
        c.push_clip({x, y, dw(), dh()});    // ink beyond a crop stays off the grey around the picture
        for (auto &st : E.strokes) if (!Editor::is_crop(st)) draw(st);
        if (drawing) draw(live);
        c.pop_clip();
        float w = dw(), h = dh();
        auto shade = [&](float rx, float ry, float rw, float rh, Color col) {
            c.fill({x, y, w, ry}, col);
            c.fill({x, y + ry + rh, w, h - ry - rh}, col);
            c.fill({x, y + ry, rx, rh}, col);
            c.fill({x + rx + rw, y + ry, w - rx - rw, rh}, col);
        };
        if (E.tool == "crop") {
            shade(cx, cy, cw, ch, Color::black(.55f));
            c.border({x + cx, y + cy, cw, ch}, 0, 2, Color::white(1));
            for (int i = 0; i < 4; i++) {
                Rect hr = handle(i);
                c.round(hr, 7, t.accent);
                c.round(hr.inset(2), 5, Color::white(1));
            }
        } else if (E.has_crop) {
            shade(E.crop[0] * E.zoom, E.crop[1] * E.zoom, E.crop[2] * E.zoom, E.crop[3] * E.zoom, Color::black(.6f));
        }
    }
    Rect handle(int i) const {   // window coords, 14 px
        float hx = docx() + cx + (i & 1 ? cw : 0), hy = docy() + cy + (i & 2 ? ch : 0);
        return {hx - 7, hy - 7, 14, 14};
    }
    void paint_empty(Canvas &c, const theme::T &t) {
        float s = c.scale();
        std::string sub = sk::replace_all(sk::tr("Win+Shift+S를 눌러도 돼요. 캡처하면 클립보드에 복사되고 %1에 저장돼요."), "%1", snip::folder_label());
        std::string tt = sk::tr("화면의 무엇이든 캡처하세요");
        if (!t1.same(tt, 18, Weight::SemiBold, s)) t1.set(tt, 18, Weight::SemiBold, s);
        if (!t2.same(sub, 13, Weight::Normal, s, rect.w - 32)) t2.set(sub, 13, Weight::Normal, s, rect.w - 32);
        Size bs = preferred(empty_btn, 300);
        float tot = 72 + 12 + t1.height() + 12 + t2.height() + 12 + 4 + 12 + bs.h;
        float y = rect.y + std::round((rect.h - tot) / 2), cxm = rect.x + rect.w / 2;
        // 72 px tile, accent gradient (lighter -> darker), scissors
        if (!grad || grad_of != t.accent || grad_scale != s) {
            if (grad) pixman_image_unref(grad);
            int n = int(std::lround(72 * s));
            grad = pixman_image_create_bits(PIXMAN_a8r8g8b8, n, n, nullptr, n * 4);
            auto lit = [](uint8_t v, float k) { return uint16_t(std::min(255.f, v * k) * 257); };
            pixman_gradient_stop_t st[2] = {
                {pixman_int_to_fixed(0), {lit(t.accent.r, 1.25f), lit(t.accent.g, 1.25f), lit(t.accent.b, 1.25f), 0xffff}},
                {pixman_int_to_fixed(1), {lit(t.accent.r, .8f), lit(t.accent.g, .8f), lit(t.accent.b, .8f), 0xffff}}};
            pixman_point_fixed_t p0 = {0, 0}, p1 = {0, pixman_int_to_fixed(n)};
            pixman_image_t *g = pixman_image_create_linear_gradient(&p0, &p1, st, 2);
            pixman_image_composite32(PIXMAN_OP_SRC, g, nullptr, grad, 0, 0, 0, 0, 0, 0, n, n);
            pixman_image_unref(g);
            grad_of = t.accent; grad_scale = s;
        }
        c.image_round(grad, std::round(cxm - 36), y, theme::T::rLg);
        draw_glyph(c, "scissors", std::round(cxm), y + 36, 34, Color::white(1), 2);
        y += 72 + 12;
        c.text(t1, std::round(cxm - t1.width() / 2), y + t1.ascent(), t.text1());
        y += t1.height() + 12;
        c.text(t2, std::round(cxm - t2.width() / 2), y + t2.ascent(), t.text2());
    }

    uint32_t cursor_shape() const override {
        if (!E.image) return 0;
        if (E.tool == "pen" || E.tool == "highlighter") return 8;   // crosshair
        if (E.tool == "eraser") return 4;                           // pointer
        if (E.tool == "crop") {
            Window *win = window();
            float mx = win ? win->mouse_x() : -1, my = win ? win->mouse_y() : -1;
            int h = drag_h >= 0 ? drag_h : crop_hit(mx, my);
            if (h == 0 || h == 3) return 29;                        // nwse-resize
            if (h == 1 || h == 2) return 28;                        // nesw-resize
            if (h == 4) return 13;                                  // move
        }
        return 0;
    }
    int crop_hit(float x, float y) const {
        for (int i = 0; i < 4; i++) { Rect r = handle(i); if (Rect{r.x - 6, r.y - 6, r.w + 12, r.h + 12}.contains(x, y)) return i; }
        Rect in{docx() + cx + 12, docy() + cy + 12, cw - 24, ch - 24};
        return in.contains(x, y) ? 4 : -1;
    }
    Pt ip(float x, float y) const { return {(x - docx()) / E.zoom, (y - docy()) / E.zoom}; }
    bool inside_doc(float x, float y) const { return Rect{docx(), docy(), dw(), dh()}.contains(x, y); }

    void erase(Pt p) {
        size_t before = E.strokes.size();
        E.strokes.erase(std::remove_if(E.strokes.begin(), E.strokes.end(), [&](const Stroke &s) {
            if (Editor::is_crop(s)) return false;
            for (auto &q : s.pts) if (std::hypot(q.x - p.x, q.y - p.y) < s.width / 2 + 8 / E.zoom) return true;
            return false;
        }), E.strokes.end());
        if (E.strokes.size() != before) { E.forget_redo(); E.refresh(); }
    }

    bool on_press(float x, float y, int b) override {
        if (!E.image || b != 0x110) return false;
        px_ = x; py_ = y;
        if (E.tool == "crop") {
            drag_h = crop_hit(x, y);
            dpx = x; dpy = y;
            return true;
        }
        if ((E.tool == "pen" || E.tool == "highlighter" || E.tool == "eraser") && inside_doc(x, y)) {
            if (E.tool == "eraser") { erase(ip(x, y)); drawing = false; return true; }
            bool hl = E.tool == "highlighter";
            live = Stroke{E.tool, hl ? Color::rgb(0xF5D547) : E.pen_color(), hl ? 18.f : 4.f, {ip(x, y)}};
            drawing = true;
            update();
            return true;
        }
        if (E.tool.empty()) { panning = true; return true; }
        return false;
    }
    void on_drag(float x, float y) override {
        if (E.tool == "crop" && drag_h >= 0) {
            float lx = std::clamp(x - docx(), 0.f, dw()), ly = std::clamp(y - docy(), 0.f, dh());
            if (drag_h == 4) {
                cx = std::max(0.f, std::min(dw() - cw, cx + x - dpx));
                cy = std::max(0.f, std::min(dh() - ch, cy + y - dpy));
                dpx = x; dpy = y;
            } else {
                if ((drag_h & 1) == 0) { float r = cx + cw; cx = std::min(lx, r - 10); cw = r - cx; } else cw = std::max(10.f, lx - cx);
                if ((drag_h & 2) == 0) { float bt = cy + ch; cy = std::min(ly, bt - 10); ch = bt - cy; } else ch = std::max(10.f, ly - cy);
            }
            arrange(); update();
            return;
        }
        if (E.tool == "eraser") { erase(ip(x, y)); return; }
        if (drawing) { live.pts.push_back(ip(x, y)); update(); return; }
        if (panning) { offx -= x - px_; offy -= y - py_; px_ = x; py_ = y; arrange(); update(); }
    }
    void on_release(float, float, int) override {
        drag_h = -1; panning = false;
        if (drawing) { drawing = false; E.strokes.push_back(std::move(live)); live = {}; E.forget_redo(); E.refresh(); }
    }
    void on_move(float, float) override { if (E.tool == "crop") update(); }
    bool on_scroll(float dx, float dy) override {
        if (!E.image) return false;
        offx += dx; offy += dy;
        arrange(); update();
        return true;
    }
};

// a tool tile: IconButton with a colour bar (pen colour / highlighter yellow)
class ToolTile : public IconButton {
public:
    std::string tool;
    std::function<Color()> bar;
    ToolTile(std::string t, std::string glyph_, std::string tip_) : IconButton(glyph_, {}, tip_), tool(std::move(t)) {
        checkable = true;
        clicked = [this] { E.set_tool(E.tool == tool ? "" : tool); };
    }
    void paint(Canvas &c, const Rect &dirty) override {
        IconButton::paint(c, dirty);
        if (bar) c.round({rect.x + rect.w / 2 - 7, rect.y + rect.h - 6, 14, 3}, 1.5f, bar().with_alpha(op()));
    }
};

void Editor::refresh() {
    bool img = bool(image);
    back->set_enabled(img);
    for (auto *t : tiles) { t->set_enabled(img); t->checked = tool == static_cast<ToolTile *>(t)->tool; t->update(); }
    undo_b->set_enabled(!strokes.empty());
    redo_b->set_enabled(!redo_stack.empty());
    right->set_enabled(img);
    zoom_l->set_text(std::to_string(int(std::lround(zoom * 100))) + "%");
    if (doc) { doc->arrange(); doc->update(); }
    w->request_layout();
}

void Editor::set_tool(const std::string &t) {
    tool = t;
    if (tool == "crop") doc->begin_crop();
    refresh();
}

void Editor::set_zoom(float z) {
    // keep the point at the centre of the view where it is
    float cxr = doc->rect.w / 2, cyr = doc->rect.h / 2;
    float ix = (doc->offx + cxr - std::max(24.f, (doc->cont_w() - doc->dw()) / 2)) / zoom;
    float iy = (doc->offy + cyr - std::max(24.f, (doc->cont_h() - doc->dh()) / 2)) / zoom;
    float old = zoom;
    zoom = std::clamp(z, .1f, 4.f);
    if (tool == "crop") { float k = zoom / old; doc->cx *= k; doc->cy *= k; doc->cw *= k; doc->ch *= k; }
    doc->offx = ix * zoom + std::max(24.f, (doc->cont_w() - doc->dw()) / 2) - cxr;
    doc->offy = iy * zoom + std::max(24.f, (doc->cont_h() - doc->dh()) / 2) - cyr;
    refresh();
}

void Editor::fit() {
    float aw = doc->rect.w - 48, ah = doc->rect.h - 48;
    if (aw <= 0 || ah <= 0 || !image) return;    // not laid out yet: refit once it is (DocView::arrange)
    zoom = std::max(.05f, std::min({1.f, aw / image->w(), ah / image->h()}));
    doc->offx = doc->offy = 0;
    refresh();
}

// ---------------------------------------------------------------- delayed snip: the seconds left, in the middle of
// the screen (a click-through overlay, gone 150 ms before the picture is taken so it is never in it)
class CountView : public Widget {
public:
    int n = 0;
    TextLayout t;
    void paint(Canvas &c, const Rect &) override {
        float s = c.scale();
        std::string txt = std::to_string(n);
        if (!t.same(txt, 34, Weight::SemiBold, s)) t.set(txt, 34, Weight::SemiBold, s);
        Rect r{std::round(rect.x + rect.w / 2 - 44), std::round(rect.y + rect.h / 2 - 44), 88, 88};
        c.round(r, 44, Color::black(.6f));
        c.text(t, std::round(r.x + (r.w - t.width()) / 2), std::round(r.y + (r.h - t.ascent()) / 2 + t.ascent() - 2), Color::white(1));
    }
};
struct Countdown {
    Window *win = nullptr;          // made once, then only shown and hidden
    CountView *view = nullptr;
    int run = 0;                    // timers of an earlier countdown do nothing
    void start(int secs) {
        if (!win) {
            win = new Window(sk::tr("캡처 도구 오버레이"), Window::FullScreenOverlay, false);
            win->set_input_passthrough(true);
            view = new CountView;
            win->set_root(view);
        }
        int id = ++run;
        view->n = secs;
        view->update();
        win->show();
        for (int k = 1; k < secs; k++)
            Loop::get().after(k * 1000, [this, id, secs, k] { if (id == run) { view->n = secs - k; view->update(); } });
        Loop::get().after(secs * 1000 - 150, [this, id] { if (id == run) win->hide(); });
    }
};
Countdown g_count;

void Editor::new_snip() {
    if (busy) return;
    busy = true;
    bool was = w->visible();
    w->hide();
    // 250 ms more when the window was up: the grab comes after it is gone
    if (delay > 0) g_count.start(delay);
    snip::grab(delay * 1000 + (was ? 250 : 0), [this](Img img, std::string msg) {
        busy = false;
        if (!img) { w->show(); w->toast(msg, "x-circle"); return; }
        if (full_after || snip_mode == "full") { full_after = false; load(img); return; }
        overlay.mode = snip_mode;
        overlay.start(img);
    });
}

void Editor::load(Img img) {
    image = img;
    strokes.clear(); forget_redo(); crop_undo.clear(); has_crop = false;
    zoom = 1;
    if (tool == "crop") tool = "";
    w->show();
    w->activate();
    fit();
    refresh();
    publish(img);
}

void Editor::crop_to(float x, float y, float cw, float ch) {
    if (!image || cw < 1 || ch < 1) return;
    float cr[4] = {x, y, cw, ch};
    Img out = snip::compose(image, {}, cr);
    if (!out) return;
    crop_undo.push_back(image);
    image = out;
    shift_ink(-x, -y);
    Stroke mark;
    mark.tool = "__crop__";
    mark.pts.push_back({x, y});
    strokes.push_back(mark);
    forget_redo();
    has_crop = false;
    fit();
    refresh();
}

void Editor::publish(Img img) {
    // clipboard + 사진 › 스크린샷: encoded once (zlib level 3) in a worker, the window does not wait
    auto *res = new std::pair<std::string, std::string>;
    sk::work::run([img, res] {
        res->first = snip::png(img, 3);
        std::string p = res->first.empty() ? "" : snip::auto_path();
        if (!p.empty() && sk::write_file(p, res->first, 0644)) res->second = p;
    }, [this, res] {
        snip::to_clipboard(res->first);
        last_saved = res->second;
        w->toast(!last_saved.empty() ? sk::replace_all(sk::tr("클립보드에 복사하고 %1에 저장했어요"), "%1", snip::folder_label())
                                     : sk::tr("클립보드에 복사했어요"), "check");
        delete res;
    });
}

void Editor::copy_out() {
    if (!image) return;
    Img img = image;
    auto st = ink();
    float cr[4] = {crop[0], crop[1], has_crop ? crop[2] : 0, has_crop ? crop[3] : 0};
    std::vector<float> crv(cr, cr + 4);
    auto *out = new std::string;
    sk::work::run([img, st, crv, out] { *out = snip::png(snip::compose(img, st, crv.data()), 1); }, [this, out] {
        if (!out->empty()) { snip::to_clipboard(*out); w->toast(sk::tr("클립보드에 복사했어요"), "check"); }
        delete out;
    });
}

void Editor::save_as() {
    if (!image) return;
    portal::ChooserOptions o;
    o.title = sk::tr("다른 이름으로 저장");
    o.save = true;
    // the same name and folder as the automatic copy (사진 › 스크린샷, "스크린샷 <date time>"): one Enter saves
    std::string sug = snip::auto_path();
    if (!sug.empty()) { o.current_folder = sk::dirname(sug); o.current_name = sk::basename(sug); }
    else o.current_folder = snip::pictures_dir();
    o.filters = {{sk::tr("PNG 이미지 (*.png)"), {"*.png"}}, {sk::tr("JPEG 이미지 (*.jpg)"), {"*.jpg"}}};
    portal::choose_file(o, [this](std::vector<std::string> uris) {
        if (uris.empty() || !image) return;
        std::string p = portal::uri_to_path(uris[0]);
        if (p.empty()) return;
        std::string base = sk::basename(p);
        if (base.find('.') == std::string::npos) p += ".png";      // defaultSuffix
        Img img = image;
        auto st = ink();
        std::vector<float> crv = {crop[0], crop[1], has_crop ? crop[2] : 0, has_crop ? crop[3] : 0};
        auto *ok = new bool(false);
        sk::work::run([img, st, crv, p, ok] { *ok = snip::save_file(snip::compose(img, st, crv.data()), p, 6); }, [this, ok] {
            if (*ok) w->toast(sk::tr("저장했어요"), "check");
            delete ok;
        });
    });
}

void Editor::more_menu() {
    std::vector<MenuItem> items;
    MenuItem open;
    open.text = sk::tr("파일 위치 열기"); open.glyph = "folder-open"; open.enabled = !last_saved.empty();
    open.fn = [this] { proc::detach({"xdg-open", sk::dirname(last_saved)}); };
    items.push_back(open);
    MenuItem colours;
    colours.text = sk::tr("펜 색"); colours.glyph = "pen";      // a glyph like its neighbours: the text lines up
    struct C { const char *ko; uint32_t rgb; bool accent; };
    for (C c : {C{"강조 색", 0, true}, C{"검정", 0x111111, false}, C{"흰색", 0xFFFFFF, false}, C{"빨강", 0xE5484D, false},
                C{"파랑", 0x3E7BFA, false}, C{"초록", 0x30A46C, false}}) {
        MenuItem m;
        m.text = sk::tr(c.ko);
        m.checkable = true;
        m.checked = c.accent ? pen_accent : (!pen_accent && pen == Color::rgb(c.rgb));
        m.fn = [this, c] { pen_accent = c.accent; if (!c.accent) pen = Color::rgb(c.rgb); refresh(); };
        colours.sub.push_back(m);
    }
    items.push_back(colours);
    MenuItem clear;
    clear.text = sk::tr("잉크 모두 지우기"); clear.glyph = "trash"; clear.enabled = !ink().empty();
    clear.fn = [this] {    // the ink only: a crop stays (and stays undoable)
        forget_redo();
        strokes.erase(std::remove_if(strokes.begin(), strokes.end(), [](const Stroke &s) { return !is_crop(s); }), strokes.end());
        refresh();
    };
    items.push_back(clear);
    Menu::popup(w, more->rect.x - 180, more->rect.y + more->rect.h + 2, items);
}

bool Editor::key(const KeyEvent &e) {
    if (!e.pressed || !e.ctrl) return false;
    xkb_keysym_t s = e.sym;
    if (s >= 'A' && s <= 'Z') s += 32;
    if (s == XKB_KEY_n) { new_snip(); return true; }
    if (s == XKB_KEY_c) { copy_out(); return true; }
    if (s == XKB_KEY_s) { if (image) save_as(); return true; }
    if (s == XKB_KEY_z && !e.shift) { undo(); return true; }
    if (s == XKB_KEY_y || (s == XKB_KEY_z && e.shift)) { redo(); return true; }
    if (s == XKB_KEY_plus || s == XKB_KEY_equal || s == XKB_KEY_KP_Add) { set_zoom(zoom + .1f); return true; }
    if (s == XKB_KEY_minus || s == XKB_KEY_KP_Subtract) { set_zoom(zoom - .1f); return true; }
    return false;
}

// the editor's root: toolbar (48) over the canvas; refits at 100 % when the size changes
class Root : public Box {
public:
    Root() : Box(Box::Column, 0) {}
    void arrange() override {
        float ow = E.doc ? E.doc->rect.w : 0, oh = E.doc ? E.doc->rect.h : 0;
        Box::arrange();
        if (E.doc && E.image && E.zoom == 1.f && (E.doc->rect.w != ow || E.doc->rect.h != oh))
            Loop::get().defer([] { E.fit(); });
    }
};

// the toolbar tells its width: below 940 px (a 1280x800 screen at 150 %) Copy and Save show only their icons and the
// delay menu hides, so Copy, Save and ... stay on screen (global retest 3 G14: they were cut off)
class SnipBar : public Box {
public:
    using Box::Box;
    std::function<void(bool)> compact;
    void arrange() override {
        bool c = rect.w > 0 && rect.w < 940;
        if (compact && c != compact_) { compact_ = c; Loop::get().defer([this, c] { compact(c); }); }
        Box::arrange();
    }
private:
    bool compact_ = false;
};

void build() {
    auto *w = new Window(sk::tr("캡처 도구"), "org.delayos.Snip", 1000, 640);
    E.w = w;
    w->set_min_size(640, 400);
    auto *root = new Root;
    auto *bar = root->add<SnipBar>(Box::Row, 6);
    bar->fixed_h = 48;
    bar->pad[1] = 8; bar->pad[3] = 8;
    auto vc = [](Widget *x) { x->valign = Align::Center; return x; };
    E.back = static_cast<IconButton *>(vc(bar->add<IconButton>("arrow-left", [] {
        E.image = nullptr; E.strokes.clear(); E.forget_redo(); E.crop_undo.clear(); E.has_crop = false; E.refresh();
    }, sk::tr("뒤로"))));
    auto *nb = static_cast<Button *>(vc(bar->add<Button>(sk::tr("새 캡처"), [] { E.new_snip(); })));
    nb->variant = Button::Accent; nb->glyph = "plus"; nb->fixed_h = 30;
    static const char *modes[] = {"rect", "free", "window", "full"};
    static const char *mode_glyphs[] = {"rect", "lasso", "window", "fullscreen"};     // the capture bar's icons
    static Dropdown *md = nullptr;
    md = static_cast<Dropdown *>(vc(bar->add<Dropdown>(std::vector<std::string>{sk::tr("사각형"), sk::tr("자유형"), sk::tr("창"), sk::tr("전체 화면")}, 0,
                                                              [](int i) { if (i >= 0 && i < 4) { E.snip_mode = modes[i]; md->glyph = mode_glyphs[i]; md->update(); } })));
    md->flat = true; md->glyph = "rect"; md->font_size = 12; md->fixed_w = 130; md->fixed_h = 30;
    static const int delays[] = {0, 3, 5, 10};
    auto *dd = static_cast<Dropdown *>(vc(bar->add<Dropdown>(std::vector<std::string>{sk::tr("지연 없음"), sk::tr("3초 지연"), sk::tr("5초 지연"), sk::tr("10초 지연")}, 0,
                                                              [](int i) { if (i >= 0 && i < 4) E.delay = delays[i]; })));
    dd->flat = true; dd->glyph = "timer"; dd->font_size = 12; dd->fixed_w = 118; dd->fixed_h = 30;   // no room to spare in the toolbar: the en labels are short ("3 s"; the timer glyph says delay)
    auto sep = [&] { auto *s = bar->add<Separator>(); s->fixed_w = 1; s->fixed_h = 22; s->valign = Align::Center; };
    sep();
    auto tile = [&](const char *t, const char *g, const char *tip, std::function<Color()> col) {
        auto *x = bar->add<ToolTile>(t, g, sk::tr(tip));
        x->valign = Align::Center;
        x->bar = std::move(col);
        E.tiles.push_back(x);
    };
    tile("pen", "pen", "볼펜", [] { return E.pen_color(); });
    tile("highlighter", "highlighter", "형광펜", [] { return Color::rgb(0xF5D547); });
    tile("eraser", "eraser", "지우개", nullptr);
    tile("crop", "crop", "이미지 자르기", nullptr);
    sep();
    E.undo_b = static_cast<IconButton *>(vc(bar->add<IconButton>("undo", [] { E.undo(); }, sk::tr("실행 취소 (Ctrl+Z)"))));
    E.redo_b = static_cast<IconButton *>(vc(bar->add<IconButton>("redo", [] { E.redo(); }, sk::tr("다시 실행 (Ctrl+Y)"))));
    bar->add<Spacer>(0, 1);
    E.right = bar->add<Box>(Box::Row, 4);
    E.right->valign = Align::Center;
    vc(E.right->add<IconButton>("zoom-out", [] { E.set_zoom(E.zoom - .1f); }, sk::tr("축소")));
    E.zoom_l = static_cast<Label *>(vc(E.right->add<Label>("100%", 12)));
    E.zoom_l->tone = Tone::Secondary; E.zoom_l->fixed_w = 40; E.zoom_l->text_align = Align::Center;
    vc(E.right->add<IconButton>("zoom-in", [] { E.set_zoom(E.zoom + .1f); }, sk::tr("확대")));
    E.right->add<Spacer>(6, 0);
    auto *cb = static_cast<Button *>(vc(E.right->add<Button>(sk::tr("복사"), [] { E.copy_out(); })));
    cb->variant = Button::Ghost; cb->glyph = "copy"; cb->fixed_h = 30; cb->font_size = 12;
    auto *sb = static_cast<Button *>(vc(E.right->add<Button>(sk::tr("저장"), [] { E.save_as(); })));
    sb->variant = Button::Ghost; sb->glyph = "save"; sb->fixed_h = 30; sb->font_size = 12;
    // G27: a Ghost button like Copy and Save: the IconButton grey looked disabled next to them
    E.more = static_cast<Button *>(vc(E.right->add<Button>("", [] { E.more_menu(); })));
    E.more->variant = Button::Ghost; E.more->glyph = "more"; E.more->fixed_h = 30; E.more->fixed_w = 32; E.more->tip = sk::tr("더 보기");
    cb->tip = sk::tr("복사"); sb->tip = sk::tr("저장");
    bar->compact = [bar, cb, sb, dd](bool c) {
        cb->set_text(c ? std::string() : std::string(sk::tr("복사"))); sb->set_text(c ? std::string() : std::string(sk::tr("저장")));
        dd->visible = !c;
        bar->relayout();
    };
    E.doc = root->add<DocView>();
    E.doc->stretch = 1;
    w->set_root(root);
    w->on_key = [](const KeyEvent &e) { return E.key(e); };
    w->on_close = [] { E.quit(); return true; };
    E.overlay.done = [](Img img) { E.load(img); };
    E.overlay.cancelled = [] {
        if (!E.image && E.start_mode != "app") E.quit();
        else E.w->show();
    };
    E.refresh();
}
} // namespace

int main(int argc, char **argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    auto has = [&](const char *f) { return std::find(args.begin(), args.end(), f) != args.end(); };
    // one instance: a second start hands its arguments over (Win+Shift+S while the editor is open)
    if (sk::instance::forward("org.delayos.Snip", args)) return 0;
    E.start_mode = has("--app") ? "app" : has("--full") ? "full" : "snip";
    if (!app::init(argc, argv, nullptr)) return 1;
    app::quit_on_last_window = false;
    build();
    sk::instance::listen("org.delayos.Snip", [](std::vector<std::string> a, std::string token) {
        if (std::find(a.begin(), a.end(), "--app") != a.end()) { E.w->show(); E.w->activate(token); }
        else { E.full_after = std::find(a.begin(), a.end(), "--full") != a.end(); E.new_snip(); }
    });
    if (E.start_mode == "app") E.w->show();
    else { E.full_after = E.start_mode == "full"; E.new_snip(); }
    int rc = app::run();
    sk::instance::release();
    return rc;
}
