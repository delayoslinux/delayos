// 하는 일: panes.h 의 사이드바, 홈 화면, 세부 정보 창, 빠른 보기, 속성 대화 상자들 구현.
// 부르는 곳: src/files/main.cpp.
#include "panes.h"
#include "../common/uikit.h"
#include "panes.h"
#include "../common/uikit.h"
#include "core/fileops.h"
#include <xkbcommon/xkbcommon-keysyms.h>
#include <cmath>
#include <memory>

namespace dsf {

static std::string qarg(std::string s, const std::vector<std::string> &a) {
    for (size_t i = 0; i < a.size(); i++) {
        std::string k = "%" + std::to_string(i + 1);
        size_t p = s.find(k);
        if (p != std::string::npos) s.replace(p, k.size(), a[i]);
    }
    return s;
}
static float base_mid(const TextLayout &t, float cy) { return std::round(cy - t.height() / 2 + t.ascent()); }

static Box *col_box(float sp = 0) { return new Box(Box::Column, sp); }
static Box *row_box(float sp = 0) { return new Box(Box::Row, sp); }

DetailsPane::DetailsPane(Backend &b) : b_(b) {
    fixed_w = 300;
    scroll_ = add<Scroll>();
}
void DetailsPane::show_for(const std::string &p, bool picked, bool in_trash) {
    path = p;
    picked_ = picked;
    in_trash_ = in_trash;
    refresh();
}
void DetailsPane::refresh() {
    info_ = visible && !path.empty() ? core::info::info(path, b_.conf.showHidden) : core::info::Info{};
    build();
}
void DetailsPane::arrange() { scroll_->place({rect.x + 1, rect.y, rect.w - 1, rect.h}); }
void DetailsPane::paint(Canvas &c, const Rect &d) {
    c.fill(rect, th().windowBg());
    c.fill({rect.x, rect.y, 1, rect.h}, th().divider());
    paint_children(c, d);
}
void DetailsPane::build() {
    auto *col = col_box(0);
    col->pad[0] = 12;
    col->pad[1] = 12;
    col->pad[2] = 24;
    col->pad[3] = 13;
    if (!info_.ok) {
        col->add<Spacer>(48, 0);
        col->add<Painter>([](Canvas &c, const Rect &r) { draw_glyph(c, "panel-right", r.x + r.w / 2, r.y + 20, 40, th().text3(), 1.2f); }, -1, 40);
        col->add<Spacer>(8, 0);
        auto *l = col->add<Label>(core::tr("항목을 선택하면 세부 정보가 표시돼요"), 12);
        l->tone = Tone::Secondary;
        l->wrap = true;
        l->text_align = Align::Center;
        scroll_->set_content(col);
        relayout();
        return;
    }
    auto inf = std::make_shared<core::info::Info>(info_);
    col->add<Painter>([this, inf](Canvas &c, const Rect &r) {
        const auto &T = th();
        bool text = inf->is_text;
        c.round(r, TT::rMd, text ? (T.dark ? Color::rgb(0x0A0C11) : Color::rgb(0xFFFFFF)) : T.card());
        c.border(r, TT::rMd, 1, T.divider());
        if (inf->is_image) {
            if (pixman_image_t *img = ThumbCache::get().image(b_, inf->path, true)) {
                float sc = c.scale(), iw = pixman_image_get_width(img) / sc, ih = pixman_image_get_height(img) / sc;
                float k = std::min((r.w - 12) / std::max(1.f, iw), (r.h - 12) / std::max(1.f, ih));
                float w = iw * k, h = ih * k;
                c.image_scaled(img, {std::round(r.x + (r.w - w) / 2), std::round(r.y + (r.h - h) / 2), std::round(w), std::round(h)});
            }
            return;
        }
        if (text) {
            TextBlock tb;
            tb.set(inf->preview, 10, Weight::Normal, c.scale(), r.w - 20, int((r.h - 20) / 12.5f));
            c.push_clip(r.inset(10));
            tb.draw(c, r.x + 10, r.y + 10, T.text2());
            c.pop_clip();
            return;
        }
        draw_file_icon(c, b_, {inf->path, inf->icon, "", inf->is_dir, false}, r.x + (r.w - 72) / 2, r.y + (r.h - 72) / 2, 72);
    }, -1, 150);
    col->add<Spacer>(12, 0);
    auto *nm = col->add<QText>(info_.name, 16, Weight::SemiBold);
    nm->wrap = true;
    nm->max_lines = 3;
    auto *kd = col->add<QText>(info_.is_dir ? core::tr("폴더") : info_.kind, 12);
    kd->top_pad = 2;
    kd->tone = Tone::Secondary;
    col->add<Spacer>(10, 0);
    auto *btns = col->add<Box>(Box::Row, 6);
    std::string p = path;
    btns->add<IconButton>("folder-open", [this, p] { if (open_requested) open_requested(p); }, core::tr("열기"));
    btns->add<IconButton>("link", [this, p] { b_.copy_text(p); if (toast) toast(core::tr("경로를 복사했어요")); }, core::tr("경로 복사"));
    auto *rn = btns->add<IconButton>("rename", [this, p] { if (rename_requested) rename_requested(p); }, core::tr("이름 바꾸기"));
    rn->enabled = picked_ && !in_trash_;
    btns->add<IconButton>("copy", [this, p] { b_.set_clipboard({p}, false); if (toast) toast(core::tr("복사했어요")); }, core::tr("복사"));
    auto *tb = btns->add<IconButton>("trash", [this, p] { if (b_.trash_one) b_.trash_one(p); }, core::tr("휴지통으로 이동"));
    tb->enabled = picked_ && !in_trash_;      // never the open folder itself (Findings 5)
    btns->add<IconButton>("info", [this] { if (more_requested) more_requested(); }, core::tr("속성"));
    btns->add<Spacer>(0, 1);
    col->add<Spacer>(8, 0);
    col->add<Painter>([](Canvas &c, const Rect &r) { c.fill(r, th().divider()); }, -1, 1);
    col->add<Spacer>(10, 0);
    std::vector<std::pair<std::string, std::string>> rows;
    if (info_.is_dir)
        rows = {{core::tr("포함"), info_.contains}, {core::tr("수정한 날짜"), info_.modified}, {core::tr("만든 날짜"), info_.created},
                {core::tr("위치"), info_.where}};
    else
        rows = {{core::tr("크기"), info_.size}, {core::tr("수정한 날짜"), info_.modified}, {core::tr("만든 날짜"), info_.created},
                {core::tr("연 날짜"), info_.opened}, {core::tr("위치"), info_.where}};
    for (const auto &[k, v] : rows) {
        auto *a = col->add<QText>(k, 11);
        a->tone = Tone::Secondary;
        auto *b = col->add<QText>(v.empty() ? "—" : v, 12);
        b->wrap = true;
        col->add<Spacer>(8, 0);
    }
    scroll_->set_content(col);
    relayout();
    update();
}

// ============================================================ QuickLook
class QuickLook : public Overlay {
public:
    QuickLook(Backend &b, std::string p, core::info::Info inf, std::function<void(const std::string &)> open)
        : b_(b), path_(std::move(p)), info_(std::move(inf)), open_(std::move(open)) {
        modal = true;
        auto *ob = add<Button>(core::tr("열기"), [this] { auto o = open_; auto p = path_; dismiss(); if (o) o(p); });
        ob->variant = Button::Accent;
        ob->fixed_w = 64;
        ob->fixed_h = 30;
        open_btn_ = ob;
        auto *x = add<IconButton>("x", [this] { dismiss(); });
        x->box = 30;
        close_ = x;
        if (info_.is_text) {
            ta_ = add<TextArea>();
            ta_->read_only = true;
            ta_->mono = true;
            ta_->framed = false;
            ta_->wrap = true;
            ta_->font_size = 13;
            ta_->set_text(info_.preview);
        }
    }
    ~QuickLook() override;
    Rect card() const {
        float w = std::min(rect.w - 48, std::max(520.f, rect.w * .72f)), h = std::min(rect.h - 40, std::max(380.f, rect.h * .84f));
        return {std::round(rect.x + (rect.w - w) / 2), std::round(rect.y + (rect.h - h) / 2), std::round(w), std::round(h)};
    }
    void position(const Rect &win) override { rect = win; }
    void arrange() override {
        Rect cr = card();
        close_->place({cr.x + cr.w - 12 - 30, cr.y + 14, 30, 30});
        open_btn_->place({cr.x + cr.w - 12 - 30 - 8 - 64, cr.y + 14, 64, 30});
        if (ta_) ta_->place({cr.x + 12 + 16, cr.y + 58 + 16, cr.w - 24 - 32, cr.h - 58 - 12 - 32});
    }
    Size measure(float) override { return {rect.w, rect.h}; }
    void paint(Canvas &c, const Rect &d) override {
        const auto &T = th();
        Rect cr = card();
        c.round(cr, TT::rLg, T.dark ? Color::rgb(0x1A1D24) : Color::rgb(0xFAFAFB));
        c.border(cr, TT::rLg, 1, T.popupRim());
        draw_file_icon(c, b_, {path_, info_.icon, "", info_.is_dir, false}, cr.x + 16, cr.y + 16, 26);
        float sc = c.scale(), tw = cr.w - 54 - 130;
        TextLayout a, s;
        a.set(elide_middle(info_.name, 15, Weight::SemiBold, tw), 15, Weight::SemiBold, sc);
        std::string sub = (info_.is_dir ? core::tr("폴더 · ") + info_.contains : info_.kind + " · " + info_.size) + " · " + info_.modified_long;
        s.set(sub, 12, Weight::Normal, sc, tw);
        float h = a.height() + s.height(), y = std::round(cr.y + (58 - h) / 2);
        c.text(a, cr.x + 54, y + a.ascent(), T.text1());
        c.text(s, cr.x + 54, y + a.height() + s.ascent(), T.text2());
        Rect bd{cr.x + 12, cr.y + 58, cr.w - 24, cr.h - 58 - 12};
        if (info_.is_image) {
            int px = int(std::ceil(std::max(bd.w, bd.h) * sc / 256)) * 256;
            if (pixman_image_t *img = ThumbCache::get().file(path_, px)) {
                float iw = pixman_image_get_width(img) / sc, ih = pixman_image_get_height(img) / sc;
                float k = std::min(1.f, std::min(bd.w / std::max(1.f, iw), bd.h / std::max(1.f, ih)));
                float w = iw * k, hh = ih * k;
                c.image_scaled(img, {std::round(bd.x + (bd.w - w) / 2), std::round(bd.y + (bd.h - hh) / 2), std::round(w), std::round(hh)});
            }
        } else if (info_.is_text) {
            c.round(bd, TT::rSm, T.dark ? Color::rgb(0x0C0E13) : Color::rgb(0xFFFFFF));
        } else {
            TextLayout n;
            n.set(info_.name, 14, Weight::Normal, sc);
            float hh = 128 + 10 + n.height(), y0 = std::round(bd.y + (bd.h - hh) / 2);
            draw_file_icon(c, b_, {path_, info_.icon, "", info_.is_dir, false}, std::round(bd.x + (bd.w - 128) / 2), y0, 128);
            c.text(n, std::round(bd.x + (bd.w - n.width()) / 2), y0 + 138 + n.ascent(), T.text1());
        }
        paint_children(c, d);
    }
    bool key(const KeyEvent &e) override {
        if (e.pressed && (e.sym == XKB_KEY_space || e.sym == XKB_KEY_Escape)) { dismiss(); return true; }
        return true;
    }
    Widget *hit(float x, float y) override {
        Widget *h = Widget::hit(x, y);
        return h ? h : this;
    }
    bool on_press(float x, float y, int) override {
        Rect cr = card();
        if (x < cr.x || x >= cr.x + cr.w || y < cr.y || y >= cr.y + cr.h) dismiss();
        return true;
    }
    bool on_scroll(float, float) override { return true; }
private:
    Backend &b_;
    std::string path_;
    core::info::Info info_;
    std::function<void(const std::string &)> open_;
    Button *open_btn_ = nullptr;
    IconButton *close_ = nullptr;
    TextArea *ta_ = nullptr;
};
static QuickLook *g_ql = nullptr;
QuickLook::~QuickLook() { if (g_ql == this) g_ql = nullptr; }
QuickLook *quicklook_show(Window *w, Backend &b, const std::string &path, std::function<void(const std::string &)> open_requested) {
    if (!w || g_ql) return g_ql;
    auto inf = core::info::info(path, b.conf.showHidden);
    if (!inf.ok) return nullptr;          // gone meanwhile
    auto *q = new QuickLook(b, path, inf, std::move(open_requested));
    g_ql = q;
    q->closed = [q] { if (g_ql == q) g_ql = nullptr; };
    w->push_overlay(q);
    return q;
}
bool quicklook_shown() { return g_ql && !g_ql->closing; }
void quicklook_hide() { if (g_ql && !g_ql->closing) g_ql->dismiss(); }

// ============================================================ dialogs
static Box *kv_row(const std::string &k, const std::string &v, float kw, Label **val = nullptr, bool elide_mid = false) {
    auto *r = row_box(0);
    auto *a = r->add<Label>(k, 12);
    a->tone = Tone::Secondary;
    a->fixed_w = kw;
    auto *b = r->add<Label>(v.empty() ? "—" : v, 12);
    b->stretch = 1;
    b->wrap = !elide_mid;
    if (val) *val = b;
    return r;
}

void show_props(Window *w, Backend &b, const std::string &p) {
    if (p.empty() || p == "home:" || !w) return;
    if (core::drives::is_drive(p)) { show_drive_props(w, p); return; }
    auto inf = core::info::info(p, b.conf.showHidden);
    if (!inf.ok) return;
    auto *extra = col_box(6);
    Label *size_l = nullptr;
    std::string size = inf.is_dir ? core::tr("계산 중…") : qarg(core::tr("%1 (%2바이트)"), {inf.size, core::group_digits(inf.bytes)});
    extra->adopt(kv_row(core::tr("유형"), inf.is_dir ? core::tr("폴더") : inf.kind, 90));
    extra->adopt(kv_row(core::tr("위치"), inf.where, 90));
    extra->adopt(kv_row(core::tr("크기"), size, 90, &size_l));
    extra->adopt(kv_row(core::tr("수정한 날짜"), inf.modified, 90));
    extra->adopt(kv_row(core::tr("만든 날짜"), inf.created, 90));
    extra->adopt(kv_row(core::tr("연 날짜"), inf.opened, 90));
    auto *d = Dialog::open(w, inf.name, "", {core::tr("확인")}, [](int) {}, 0, 0, extra);
    if (!d) return;
    d->width = 420;
    w->request_layout();
    if (inf.is_dir) {
        auto alive = std::make_shared<bool>(true);
        d->closed = [alive] { *alive = false; };
        auto res = std::make_shared<std::string>();
        sk::work::run([p, res] { *res = core::fileops::dir_size_text(core::fileops::dir_size(p)); },
                      [alive, size_l, res] { if (*alive) size_l->set_text(*res); });
    }
}

void show_drive_props(Window *w, const std::string &p) {
    auto v = std::make_shared<core::drives::Volume>(core::drives::volume_info(p));
    if (!v->ok || !w) return;
    auto *extra = col_box(8);
    extra->add<Painter>([v](Canvas &c, const Rect &r) {
        draw_glyph(c, "drive", r.x + 14, r.y + r.h / 2, 28, th().text1());
        TextLayout t;
        t.set(v->name, 14, Weight::SemiBold, c.scale());
        c.text(t, r.x + 28 + 12, base_mid(t, r.y + r.h / 2), th().text1());
    }, -1, 30);
    auto divider = [&] { extra->add<Painter>([](Canvas &c, const Rect &r) { c.fill(r, th().divider()); }, -1, 1); };
    divider();
    extra->adopt(kv_row(core::tr("종류"), v->kind, 110, nullptr, true));
    extra->adopt(kv_row(core::tr("파일 시스템"), v->fs, 110, nullptr, true));
    extra->adopt(kv_row(core::tr("장치"), v->device, 110, nullptr, true));
    extra->adopt(kv_row(core::tr("마운트 위치"), v->mount, 110, nullptr, true));
    if (!v->model.empty()) extra->adopt(kv_row(core::tr("디스크"), v->model, 110, nullptr, true));
    divider();
    auto usage = [&](const std::string &k, const std::string &bytes, const std::string &shorts, bool accent, bool total) {
        extra->add<Painter>([k, bytes, shorts, accent, total](Canvas &c, const Rect &r) {
            const auto &T = th();
            float sc = c.scale(), cy = r.y + r.h / 2;
            if (!total) c.round({r.x, std::round(cy - 6), 12, 12}, 3, accent ? T.accent : T.sliderTrack());
            TextLayout a, b, s;
            a.set(k, 12, Weight::Normal, sc);
            b.set(bytes, 12, Weight::Normal, sc);
            s.set(shorts, 12, total ? Weight::SemiBold : Weight::Normal, sc);
            c.text(a, r.x + 20, base_mid(a, cy), T.text2());
            c.text(b, r.x + r.w - 70 - b.width(), base_mid(b, cy), T.text1());
            c.text(s, r.x + r.w - s.width(), base_mid(s, cy), T.text1());
        }, -1, 18);
    };
    usage(core::tr("사용 중인 공간"), v->used_bytes, v->used_text, true, false);
    usage(core::tr("여유 공간"), v->free_bytes, v->free_text, false, false);
    divider();
    usage(core::tr("용량"), v->total_bytes, v->total_text, false, true);
    auto grow = std::make_shared<Anim>(0.f);
    auto *donut = extra->add<Painter>([v, grow](Canvas &c, const Rect &r) {
        const auto &T = th();
        float cx = r.x + r.w / 2, cy = r.y + 6 + 56;
        draw_arc(c, cx, cy, 45, 22, 0, 360, T.sliderTrack(), false);
        draw_arc(c, cx, cy, 45, 22, -90, 360 * grow->v() * float(v->ratio), T.accent, false);
        TextLayout p, m;
        p.set(std::to_string(int(std::lround(v->ratio * 100))) + "%", 15, Weight::SemiBold, c.scale());
        c.text(p, std::round(cx - p.width() / 2), base_mid(p, cy), T.text1());
        m.set(core::tr("드라이브 ") + v->mount, 12, Weight::Normal, c.scale());
        c.text(m, std::round(cx - m.width() / 2), r.y + 6 + 112 + 8 + m.ascent(), T.text2());
    }, -1, 150);
    auto *d = Dialog::open(w, (v->name.empty() ? core::tr("로컬 디스크") : v->name) + core::tr(" 속성"), "", {core::tr("확인")},
                           [grow](int) {}, 0, 0, extra);
    if (!d) return;
    d->width = 440;
    d->closed = [grow] { grow->set(0); };
    grow->go(donut, 1, th().motion > 0 ? 420 : 0);
    w->request_layout();
}


// a painted part that takes clicks (cards, the 이 컴퓨터 row, recent rows)
class Clickable : public Painter {
public:
    using Painter::Painter;
    std::function<void(float, float)> clicked, right_clicked, double_clicked;
    uint32_t cursor_shape() const override { return clicked ? CURSOR_POINTER : 0; }
    void on_hover(bool) override { if (parent()) parent()->update(); update(); }   // the glow reaches outside rect
    void on_move(float, float) override { if (track_move) update(); }
    bool on_press(float, float, int b) override { return b == BTN_LEFT || (b == BTN_RIGHT && right_clicked); }
    void on_click(float x, float y, int b) override {
        if (b == BTN_LEFT && clicked) clicked(x, y);
        else if (b == BTN_RIGHT && right_clicked) right_clicked(x, y);
    }
    void on_double_click(float x, float y) override { if (double_clicked) double_clicked(x, y); }
    bool track_move = false;
};

// Flow: children left to right, wrapping
class Flow : public Widget {
public:
    float spacing = 12;
    Size measure(float avail_w) override {
        float x = 0, y = 0, lh = 0;
        for (Widget *k : kids_) {
            if (!k->visible) continue;
            Size s = preferred(k, avail_w);
            if (x > 0 && x + s.w > avail_w) { x = 0; y += lh + spacing; lh = 0; }
            x += s.w + spacing;
            lh = std::max(lh, s.h);
        }
        return {avail_w, y + lh};
    }
    void arrange() override {
        float x = 0, y = 0, lh = 0;
        for (Widget *k : kids_) {
            if (!k->visible) continue;
            Size s = preferred(k, rect.w);
            if (x > 0 && x + s.w > rect.w) { x = 0; y += lh + spacing; lh = 0; }
            k->place({rect.x + x, rect.y + y, s.w, s.h});
            x += s.w + spacing;
            lh = std::max(lh, s.h);
        }
    }
};


HomePage::HomePage(Backend &b) : b_(b) {
    scroll_ = add<Scroll>();
    refresh();
}
void HomePage::arrange() { scroll_->place(rect); }

void HomePage::refresh() {
    auto *col = col_box(0);
    col->pad[0] = 18;
    col->pad[1] = 22;
    col->pad[2] = 40;
    col->pad[3] = 22;
    col->add<Label>(b_.greeting(), 30, Weight::SemiBold);
    auto *dl = col->add<Label>(b_.date_line(), 13);
    dl->tone = Tone::Secondary;
    col->add<Spacer>(2, 0);
    auto header = [&](const std::string &t, const std::string &g, float gap) {
        col->add<Spacer>(gap - 22, 0);
        col->add<SectionHeader>(t, g, false);
    };
    auto card_bg = [this](Canvas &c, const Rect &r, const std::string &key, bool hov, bool border) {
        const auto &T = th();
        bool sel = sel_ == key;
        c.round(r, TT::rMd, sel || hov ? T.cardHover() : T.card());
        if (sel) c.border(r, TT::rMd, 1, T.accentBorder());
        else if (border) c.border(r, TT::rMd, 1, hov ? T.divider() : Color::white(T.dark ? .04f : 0));
        // TCard light: the top edge, and the accent glow while hovered / selected (Card::paint)
        if (!T.lite()) {
            theme::light_edge(c, r.x, r.y + .5f, r.w, TT::rMd * .8f, 0);
            float lit = sel ? .7f : hov ? 1.f : 0.f;
            const float off[3] = {2, 4, 7}, al[3] = {.22f, .10f, .04f};
            for (int k = 0; lit > 0 && k < 3; k++)
                c.border({r.x - off[k], r.y - off[k], r.w + 2 * off[k], r.h + 2 * off[k]}, TT::rMd + off[k], 2, T.accent.with_alpha(al[k] * lit));
        }
    };
    // 빠른 액세스: 4 columns of 84 px cards
    header(core::tr("빠른 액세스"), "star", 24);
    auto qa = b_.quick_access();
    Box *rowb = nullptr;
    for (size_t i = 0; i < qa.size(); i++) {
        if (i % 4 == 0) {
            if (i) col->add<Spacer>(10, 0);
            rowb = col->add<Box>(Box::Row, 10);
        }
        auto q = qa[i];
        auto *cd = rowb->add<Clickable>(nullptr, -1, 84);
        cd->stretch = 1;
        Clickable *cp = cd;
        cd->fn = [this, q, cp, card_bg](Canvas &c, const Rect &r) {
            const auto &T = th();
            card_bg(c, r, q.path, cp->hovered(), true);
            // Q10: a narrow card (half-width window) keeps the folder names whole: smaller side margins and type
            bool nar = r.w < 112;
            float m = nar ? 7.f : 12.f;
            draw_file_icon(c, b_, {"", "", q.glyph, true, false}, r.x + m, r.y + 10, 36);
            TextLayout t1, t2;
            t1.set(q.name, nar ? 12 : 13, Weight::SemiBold, c.scale(), r.w - 2 * m);
            t2.set(q.sub, 11, Weight::Normal, c.scale(), r.w - 2 * m);
            c.text(t1, r.x + m, r.y + 46 + t1.ascent(), T.text1());
            c.text(t2, r.x + m, r.y + 46 + t1.height() + t2.ascent(), T.text2());
        };
        cd->stretch = 1;
        cd->clicked = [this, q](float, float) { sel_ = q.path; scroll_->update(); };
        cd->double_clicked = [this, q](float, float) { if (navigate) navigate(q.path); };
    }
    for (size_t k = qa.size() % 4; k && k < 4; k++) rowb->add<Spacer>(0, 1);
    // 최근 항목
    header(core::tr("최근 항목"), "clock", 26);
    auto rec = std::make_shared<std::vector<RecentItem>>(b_.recent());
    float h = rec->empty() ? 56.f : float(rec->size()) * 36 + 12;
    auto *rc = col->add<Clickable>(nullptr, -1, h);
    Clickable *rp = rc;
    rc->track_move = true;
    rc->fn = [this, rec, rp](Canvas &c, const Rect &r) {
        const auto &T = th();
        c.border(r, TT::rMd, 1, T.divider());
        float sc = c.scale();
        if (rec->empty()) {
            TextLayout t;
            t.set(core::tr("열어 본 파일이 여기에 표시돼요."), 13, Weight::Normal, sc);
            float w = 14 + 8 + t.width(), x = std::round(r.x + (r.w - w) / 2), cy = r.y + r.h / 2;
            draw_glyph(c, "clock", x + 7, cy, 14, T.text2());
            c.text(t, x + 22, base_mid(t, cy), T.text2());
            return;
        }
        Window *w = rp->window();
        float my = w ? w->mouse_y() : -1;
        for (size_t i = 0; i < rec->size(); i++) {
            const auto &it = (*rec)[i];
            Rect rr{r.x, r.y + 6 + float(i) * 36, r.w, 36};
            bool hov = rp->hovered() && my >= rr.y && my < rr.y + rr.h;
            if (sel_ == "r:" + it.path) c.round(rr, TT::rSm, T.accentSoft());
            else if (hov) c.round(rr, TT::rSm, T.hoverSoft());
            draw_file_icon(c, b_, {it.path, it.icon, "", false, it.isImage}, rr.x + 12, rr.y + 8, 20);
            TextLayout t1, t2;
            t2.set(it.mtimeText, 12, Weight::Normal, sc);
            float dw = t2.width(), nx = rr.x + 44, dx = std::max(nx + 60, rr.x + rr.w - 16 - dw);
            t1.set(it.name, 13, Weight::Normal, sc, std::max(40.f, dx - nx - 12));      // the name gives way to the date at a narrow width
            c.text(t1, nx, base_mid(t1, rr.y + 18), T.text1());
            c.text(t2, dx, base_mid(t2, rr.y + 18), T.text2());
        }
    };
    rc->track_move = true;
    auto row_at = [rec, rp](float y) { int i = int((y - rp->rect.y - 6) / 36); return i >= 0 && i < int(rec->size()) ? i : -1; };
    rc->clicked = [this, rec, row_at](float, float y) { int i = row_at(y); if (i >= 0) { sel_ = "r:" + (*rec)[size_t(i)].path; scroll_->update(); } };
    rc->double_clicked = [this, rec, row_at](float, float y) { int i = row_at(y); if (i >= 0 && open_file) open_file((*rec)[size_t(i)].path); };
    // 드라이브
    header(core::tr("드라이브"), "drive", 26);
    auto *flow = col->add<Flow>();
    auto drive_card = [&](const std::string &key, std::function<void(Canvas &, const Rect &, bool)> body) {
        auto *cd = flow->add<Clickable>(nullptr, 360, 84);
        Clickable *cp = cd;
        cd->fn = [cp, key, body, card_bg](Canvas &c, const Rect &r) {
            card_bg(c, r, key, cp->hovered(), false);
            body(c, r, cp->hovered());
        };
        return cd;
    };
    auto ring = [](Canvas &c, const Rect &r, double used) {
        const auto &T = th();
        float cx = r.x + 14 + 28, cy = r.y + r.h / 2;
        draw_arc(c, cx, cy, 25, 6, 0, 360, T.sliderTrack(), false);
        draw_arc(c, cx, cy, 25, 6, -90, 360 * float(used), T.accent, true);
        draw_glyph(c, "drive", cx, cy, 18, T.text1());
    };
    auto *pc = drive_card("d:/", [this, ring](Canvas &c, const Rect &r, bool) {
        const auto &T = th();
        ring(c, r, b_.home_drive.used);
        float sc = c.scale(), x = r.x + 14 + 56 + 14;
        TextLayout a, b, d;
        a.set(core::tr("이 컴퓨터"), 13, Weight::SemiBold, sc);
        b.set(b_.home_drive.text, 12, Weight::Normal, sc);
        d.set(b_.home_drive.pct, 12, Weight::Normal, sc);
        float h = a.height() + b.height() + d.height() + 4, y = std::round(r.y + (r.h - h) / 2);
        c.text(a, x, y + a.ascent(), T.text1());
        y += a.height() + 2;
        c.text(b, x, y + b.ascent(), T.text2());
        y += b.height() + 2;
        c.text(d, x, y + d.ascent(), T.text2());
    });
    pc->clicked = [this](float, float) { sel_ = "d:/"; scroll_->update(); };
    pc->double_clicked = [this](float, float) { if (navigate) navigate("/"); };
    pc->right_clicked = [this](float, float) { if (drive_menu) drive_menu("/"); };
    for (const auto &dv : b_.drives) {
        auto *cd = drive_card("d:" + dv.device, [dv, ring](Canvas &c, const Rect &r, bool) {
            const auto &T = th();
            float al = dv.mounted ? 1.f : .7f;
            ring(c, r, dv.used);
            float sc = c.scale(), x = r.x + 14 + 56 + 14, w = r.x + r.w - 10 - x;
            TextLayout a, b;
            a.set(dv.name, 13, Weight::SemiBold, sc, w);
            b.set(dv.text, 12, Weight::Normal, sc, w);
            float h = a.height() + b.height() + 2, y = std::round(r.y + (r.h - h) / 2);
            c.text(a, x, y + a.ascent(), T.text1().with_alpha(al));
            c.text(b, x, y + a.height() + 2 + b.ascent(), T.text2().with_alpha(al));
        });
        cd->clicked = [this, dv](float, float) { sel_ = "d:" + dv.device; scroll_->update(); };
        cd->double_clicked = [this, dv](float, float) { if (open_drive) open_drive(dv); };
        if (dv.mounted) cd->right_clicked = [this, dv](float, float) { if (drive_menu) drive_menu(dv.path); };
    }
    float off = scroll_->offset();
    scroll_->set_content(col);
    scroll_->scroll_to(off, false);
    relayout();
    update();
}
} // namespace dsf
