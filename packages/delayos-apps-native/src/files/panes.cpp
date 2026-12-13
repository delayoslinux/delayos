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
    btns->add<IconButton>("share", [this, p] { b_.copy_text(p); if (toast) toast(core::tr("경로를 복사했어요")); }, core::tr("경로 복사"));
    auto *rn = btns->add<IconButton>("rename", [this, p] { if (rename_requested) rename_requested(p); }, core::tr("이름 바꾸기"));
    rn->enabled = picked_ && !in_trash_;
    btns->add<IconButton>("copy", [this, p] { b_.set_clipboard({p}, false); }, core::tr("복사"));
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

} // namespace dsf
