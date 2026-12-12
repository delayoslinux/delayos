// 하는 일: surface.h 구현.
//  그리기 순서: invalidate() → (이번 루프 끝에서) render() → 빈 버퍼를 골라 그 버퍼가 놓친 영역 +
//  새 손상 영역만 다시 그림 → attach/damage/commit. 프레임 콜백이 오기 전에는 다음 그리기를 미뤄요.
//  버퍼 2개 + 버퍼별 "밀린 영역" 방식이라 전체를 다시 그리거나 복사하는 일이 없어요.
#include "ui/surface.h"
#include "core/log.h"
#include "core/loop.h"
#include "ui/theme.h"
#include <cmath>
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>
#include "wl/protocols.h"
#include "fractional-scale-v1-client-protocol.h"
#include "blur-client-protocol.h"

namespace ds {

namespace {
void layer_configure(void *d, zwlr_layer_surface_v1 *, uint32_t serial, uint32_t w, uint32_t h) {
    static_cast<Surface *>(d)->on_configure(serial, w, h);
}
void layer_closed(void *d, zwlr_layer_surface_v1 *) { static_cast<Surface *>(d)->closed(); }
const zwlr_layer_surface_v1_listener layer_l = {layer_configure, layer_closed};

void frac_scale(void *d, wp_fractional_scale_v1 *, uint32_t s120) { static_cast<Surface *>(d)->on_scale(float(s120) / 120.f); }
const wp_fractional_scale_v1_listener frac_l = {frac_scale};

void surf_enter(void *d, wl_surface *, wl_output *o) { static_cast<Surface *>(d)->on_enter(o); }
void surf_leave(void *, wl_surface *, wl_output *) {}
void surf_pref_scale(void *d, wl_surface *, int32_t s) {
    if (!Wl::get().fractional) static_cast<Surface *>(d)->on_scale(float(s));
}
void surf_pref_transform(void *, wl_surface *, uint32_t) {}
const wl_surface_listener surf_l = {surf_enter, surf_leave, surf_pref_scale, surf_pref_transform};

void frame_done(void *d, wl_callback *cb, uint32_t) {
    static_cast<Surface *>(d)->on_frame(cb);
}
const wl_callback_listener frame_l = {frame_done};

struct BufRef { Surface *s; };
void buf_release(void *d, wl_buffer *b) { static_cast<Surface *>(d)->on_release(b); }
const wl_buffer_listener buf_l = {buf_release};
} // namespace

Surface::~Surface() {
    if (frame_cb_) wl_callback_destroy(frame_cb_);   // no frame_done into a deleted surface (menus, popups)
    for (auto &b : buf_) free_buf(b);
    if (blur_) org_kde_kwin_blur_release(blur_);
    if (frac_) wp_fractional_scale_v1_destroy(frac_);
    if (viewport_) wp_viewport_destroy(viewport_);
    if (layer_) zwlr_layer_surface_v1_destroy(layer_);
    if (surf_) {
        Wl &w = Wl::get();
        if (w.pointer_focus == this) w.pointer_focus = nullptr;
        if (w.keyboard_focus == this) w.keyboard_focus = nullptr;
        wl_surface_destroy(surf_);
    }
    if (configured_ || surf_) pixman_region32_fini(&damage_);
}

void Surface::create() {
    Wl &w = Wl::get();
    surf_ = wl_compositor_create_surface(w.compositor);
    wl_surface_set_user_data(surf_, this);
    wl_surface_add_listener(surf_, &surf_l, this);
    pixman_region32_init(&damage_);
    for (auto &b : buf_) pixman_region32_init(&b.stale);
    if (w.fractional && w.viewporter) {
        viewport_ = wp_viewporter_get_viewport(w.viewporter, surf_);
        frac_ = wp_fractional_scale_manager_v1_get_fractional_scale(w.fractional, surf_);
        wp_fractional_scale_v1_add_listener(frac_, &frac_l, this);
    } else if (spec_.output) {
        scale_ = float(spec_.output->scale);
    }
    make_layer();
}

void Surface::make_layer() {
    layer_ = zwlr_layer_shell_v1_get_layer_surface(Wl::get().layer_shell, surf_, spec_.output ? spec_.output->wl : nullptr,
                                                   uint32_t(spec_.layer), spec_.ns);
    zwlr_layer_surface_v1_add_listener(layer_, &layer_l, this);
}

void Surface::show() {
    if (mapped_ || want_map_) return;
    if (!surf_) create();
    if (!layer_) make_layer();   // a new layer surface each time: KWin stacks it above windows opened meanwhile
    zwlr_layer_surface_v1_set_size(layer_, uint32_t(spec_.width), uint32_t(spec_.height));
    zwlr_layer_surface_v1_set_anchor(layer_, spec_.anchor);
    zwlr_layer_surface_v1_set_exclusive_zone(layer_, spec_.exclusive);
    zwlr_layer_surface_v1_set_margin(layer_, spec_.margin[0], spec_.margin[1], spec_.margin[2], spec_.margin[3]);
    zwlr_layer_surface_v1_set_keyboard_interactivity(layer_, uint32_t(spec_.keyboard));
    // no blur on llvmpipe / potato / saver: KWin pays for it in CPU every frame
    if (spec_.blur && Wl::get().blur && !blur_ && !theme::get().lite()) {
        blur_ = org_kde_kwin_blur_manager_create(Wl::get().blur, surf_);
        org_kde_kwin_blur_commit(blur_);   // no region = the whole surface
    }
    // initial commit without a buffer: the compositor answers with configure, then we draw
    configured_ = false;
    want_map_ = true;
    wl_surface_commit(surf_);
}

void Surface::hide() {
    want_map_ = false;
    if (!mapped_) return;
    mapped_ = false;
    map_changed();
    wl_surface_attach(surf_, nullptr, 0, 0);
    wl_surface_commit(surf_);
    // S3: a re-mapped layer surface kept its old place in KWin's stack, under windows opened while it was hidden
    // (Control Center under "App support", the tray flyout not seen at all). Destroyed here, made again in show().
    if (layer_) { zwlr_layer_surface_v1_destroy(layer_); layer_ = nullptr; }
    for (auto &b : buf_) pixman_region32_union_rect(&b.stale, &b.stale, 0, 0, uint32_t(bw_), uint32_t(bh_));
}

void Surface::release_buffers() {
    if (mapped_ && !spec_.static_content) return;
    for (auto &b : buf_) if (!b.busy || !mapped_) free_buf(b);
}

void Surface::set_size(int w, int h) {
    spec_.width = w;
    spec_.height = h;
    if (layer_) { zwlr_layer_surface_v1_set_size(layer_, uint32_t(w), uint32_t(h)); if (mapped_) wl_surface_commit(surf_); }
}

void Surface::set_margin(int t, int r, int b, int l) {
    spec_.margin[0] = t; spec_.margin[1] = r; spec_.margin[2] = b; spec_.margin[3] = l;
    if (layer_) { zwlr_layer_surface_v1_set_margin(layer_, t, r, b, l); if (mapped_) wl_surface_commit(surf_); }
}

void Surface::set_exclusive(int zone) {
    spec_.exclusive = zone;
    if (layer_) { zwlr_layer_surface_v1_set_exclusive_zone(layer_, zone); if (mapped_) wl_surface_commit(surf_); }
}

void Surface::invalidate() {
    if (!surf_) return;
    pixman_region32_union_rect(&damage_, &damage_, 0, 0, uint32_t(bw_), uint32_t(bh_));
    queue_render();
}

void Surface::invalidate(const Rect &r) {
    if (!surf_ || r.empty()) return;
    int x0 = int(std::floor(r.x * scale_)) - 1, y0 = int(std::floor(r.y * scale_)) - 1;
    int x1 = int(std::ceil((r.x + r.w) * scale_)) + 1, y1 = int(std::ceil((r.y + r.h) * scale_)) + 1;
    pixman_region32_union_rect(&damage_, &damage_, x0, y0, uint32_t(x1 - x0), uint32_t(y1 - y0));
    queue_render();
}

void Surface::queue_render() {
    // a key press or a click draws at once even while the last frame is still on screen (S2: 12 ms -> paint
    // time); animation ticks and pointer motion wait for the frame callback as before
    if (render_queued_ || !configured_ || (frame_pending_ && !g_input_urgent)) return;
    render_queued_ = true;
    Loop::get().defer([this] { render_queued_ = false; render(); });
}

void Surface::on_configure(uint32_t serial, uint32_t w, uint32_t h) {
    zwlr_layer_surface_v1_ack_configure(layer_, serial);
    int nw = w ? int(w) : spec_.width, nh = h ? int(h) : spec_.height;
    bool changed = nw != w_ || nh != h_;
    w_ = nw; h_ = nh;
    configured_ = true;
    if (!want_map_) return;
    mapped_ = true;
    map_changed();
    if (changed || bw_ == 0) resized();
    invalidate();
    // draw now, inside this dispatch: the first frame of a popup must not wait a loop turn
    render_queued_ = false;
    frame_pending_ = false;
    render();
}

void Surface::on_scale(float s) {
    if (s <= 0 || s == scale_) return;
    scale_ = s;
    if (configured_ && mapped_) { resized(); invalidate(); }
}

void Surface::on_frame(wl_callback *cb) {
    wl_callback_destroy(cb);
    if (cb != frame_cb_) return;   // superseded by a later commit: only the newest one paces animation
    frame_cb_ = nullptr;
    frame_pending_ = false;
    if (animating()) invalidate();
    if (pixman_region32_not_empty(&damage_)) render();
    else if (spec_.static_content) for (auto &x : buf_) if (!x.busy) free_buf(x);   // released before the frame came
}

void Surface::on_release(wl_buffer *b) {
    for (auto &x : buf_) if (x.wl == b) x.busy = false;
    // static content: the compositor has its copy; keep no shm until the next change
    if (spec_.static_content && !frame_pending_ && !render_queued_ && !pixman_region32_not_empty(&damage_))
        for (auto &x : buf_) if (!x.busy) free_buf(x);
}

void Surface::free_buf(Buf &b) {
    if (b.img) pixman_image_unref(b.img);
    if (b.wl) wl_buffer_destroy(b.wl);
    if (b.data) munmap(b.data, b.size);
    b.img = nullptr; b.wl = nullptr; b.data = nullptr; b.size = 0; b.busy = false; b.bw = b.bh = 0;
}

void Surface::alloc(Buf &b) {
    free_buf(b);
    int stride = bw_ * 4;
    b.size = size_t(stride) * size_t(bh_);
    int fd = memfd_create("delay-shell", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0 || ftruncate(fd, off_t(b.size)) < 0) { if (fd >= 0) close(fd); return; }
    b.data = mmap(nullptr, b.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (b.data == MAP_FAILED) { b.data = nullptr; close(fd); return; }
    wl_shm_pool *pool = wl_shm_create_pool(Wl::get().shm, fd, int32_t(b.size));
    b.wl = wl_shm_pool_create_buffer(pool, 0, bw_, bh_, stride, WL_SHM_FORMAT_ARGB8888);
    wl_buffer_add_listener(b.wl, &buf_l, this);
    wl_shm_pool_destroy(pool);
    close(fd);
    b.img = pixman_image_create_bits(PIXMAN_a8r8g8b8, bw_, bh_, static_cast<uint32_t *>(b.data), stride);
    b.bw = bw_; b.bh = bh_;
    pixman_region32_fini(&b.stale);
    pixman_region32_init_rect(&b.stale, 0, 0, uint32_t(bw_), uint32_t(bh_));
}

Surface::Buf *Surface::take_buffer() {
    for (auto &b : buf_) if (!b.busy && b.img && b.bw == bw_ && b.bh == bh_) return &b;
    for (auto &b : buf_) if (!b.busy) { alloc(b); return b.img ? &b : nullptr; }
    return nullptr;   // both held by the compositor: the frame callback will retry
}

void Surface::render() {
    if (!mapped_ || !configured_ || w_ <= 0 || h_ <= 0) return;
    int nbw = int(std::lround(w_ * scale_)), nbh = int(std::lround(h_ * scale_));
    if (nbw != bw_ || nbh != bh_) {
        bw_ = nbw; bh_ = nbh;
        pixman_region32_union_rect(&damage_, &damage_, 0, 0, uint32_t(bw_), uint32_t(bh_));
    }
    pixman_region32_intersect_rect(&damage_, &damage_, 0, 0, uint32_t(bw_), uint32_t(bh_));
    if (!pixman_region32_not_empty(&damage_)) return;
    Buf *b = take_buffer();
    if (!b) { frame_pending_ = true; return; }
    // every buffer learns about this frame's damage; this one repaints what it missed too
    for (auto &x : buf_) if (x.img) pixman_region32_union(&x.stale, &x.stale, &damage_);
    Canvas c(b->img, scale_);
    c.clip(&b->stale);
    pixman_box32_t ext = *pixman_region32_extents(&b->stale);
    // clear to transparent first: widgets draw with OVER
    pixman_color_t z{0, 0, 0, 0};
    int nbox;
    pixman_box32_t *boxes = pixman_region32_rectangles(&b->stale, &nbox);
    pixman_image_fill_boxes(PIXMAN_OP_SRC, b->img, &z, nbox, boxes);
    Rect dirty{ext.x1 / scale_, ext.y1 / scale_, (ext.x2 - ext.x1) / scale_, (ext.y2 - ext.y1) / scale_};
    paint(c, dirty);
    c.clip(nullptr);
    pixman_region32_clear(&b->stale);

    wl_surface_attach(surf_, b->wl, 0, 0);
    boxes = pixman_region32_rectangles(&damage_, &nbox);
    for (int i = 0; i < nbox; i++)
        wl_surface_damage_buffer(surf_, boxes[i].x1, boxes[i].y1, boxes[i].x2 - boxes[i].x1, boxes[i].y2 - boxes[i].y1);
    pixman_region32_clear(&damage_);
    if (viewport_) wp_viewport_set_destination(viewport_, w_, h_);
    else wl_surface_set_buffer_scale(surf_, int(scale_));
    frame_cb_ = wl_surface_frame(surf_);   // an older pending one stays alive and is ignored when it fires
    wl_callback_add_listener(frame_cb_, &frame_l, this);
    frame_pending_ = true;
    b->busy = true;
    wl_surface_commit(surf_);
    wl_display_flush(Wl::get().display);
    perf_report("commit");
}

} // namespace ds

namespace ds {
Output *Surface::shown_on() const {
    auto &outs = Wl::get().outputs;
    if (entered_) for (Output *o : outs) if (o->wl == entered_) return o;
    if (spec_.output) return spec_.output;
    return outs.empty() ? nullptr : outs.front();
}

void Surface::on_enter(wl_output *o) {
    if (o == entered_) return;
    Output *before = shown_on();
    entered_ = o;
    if (shown_on() != before) output_changed();
}
} // namespace ds
