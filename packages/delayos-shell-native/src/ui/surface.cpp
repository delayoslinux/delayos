// 하는 일: surface.h 구현.
//  그리기 순서: invalidate() → (이번 루프 끝에서) render() → 빈 버퍼를 골라 그 버퍼가 놓친 영역 +
//  새 손상 영역만 다시 그림 → attach/damage/commit. 프레임 콜백이 오기 전에는 다음 그리기를 미뤄요.
//  버퍼 2개 + 버퍼별 "밀린 영역" 방식이라 전체를 다시 그리거나 복사하는 일이 없어요.
#include "ui/surface.h"
#include "core/log.h"
#include "core/loop.h"
#include "ui/theme.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>
#include <ctime>
#include "wl/protocols.h"
#include "fractional-scale-v1-client-protocol.h"
#include "blur-client-protocol.h"
#include "keyboard-shortcuts-inhibit-unstable-v1-client-protocol.h"
#include <vector>
#include <unordered_map>

// max sizes kept beside the class (0.3 ABI: Surface keeps its layout)
static std::unordered_map<const ds::Surface *, std::pair<int, int>> &g_max = *new std::unordered_map<const ds::Surface *, std::pair<int, int>>;   // never destroyed: a Surface held by an app global dies after us at exit
static std::unordered_map<const ds::Surface *, float> &g_zoom = *new std::unordered_map<const ds::Surface *, float>;   // never destroyed: a Surface held by an app global dies after us at exit
// 0.3.0-14: xdg_toplevel.configure_bounds (the work area KWin would maximise to): a window never starts or
// is held (min size) larger than it. DELAYUI_WIN_RADIUS: the bottom corners cut to the frame's top radius.
struct Bounds { int w = 0, h = 0; bool fresh = false; };
// K15: the last size of a window while it was neither maximized nor fullscreen, and a maximize asked for
// before the window had its role (a remembered maximized window)
static std::unordered_map<const ds::Surface *, std::pair<int, int>> &g_normal = *new std::unordered_map<const ds::Surface *, std::pair<int, int>>;
static std::unordered_map<const ds::Surface *, bool> &g_want_max = *new std::unordered_map<const ds::Surface *, bool>;
// M17: keyboard shortcuts inhibitors (nullptr: asked for before the wl_surface exists)
static std::unordered_map<const ds::Surface *, zwp_keyboard_shortcuts_inhibitor_v1 *> &g_inhibit = *new std::unordered_map<const ds::Surface *, zwp_keyboard_shortcuts_inhibitor_v1 *>;
namespace ds { extern zwp_keyboard_shortcuts_inhibit_manager_v1 *g_shortcuts_inhibit; }
static std::unordered_map<const ds::Surface *, Bounds> &g_bounds = *new std::unordered_map<const ds::Surface *, Bounds>;   // never destroyed: a Surface held by an app global dies after us at exit
// M4: a window snapped to a side or quarter (any tiled edge): its size is the tile, not one to remember
static std::unordered_map<const ds::Surface *, bool> &g_tiled = *new std::unordered_map<const ds::Surface *, bool>;
namespace ds { bool surface_tiled(const Surface *s) { auto i = g_tiled.find(s); return i != g_tiled.end() && i->second; } }
// alpha (0..255) of the shadow put in the cut-off bottom corners: about what the Aurorae shadow has at the window edge
static int corner_shade() {
    static int a = [] { const char *e = getenv("DELAYUI_CORNER_SHADE"); return e ? std::clamp(atoi(e), 0, 255) : 62; }();   // K17/M7 retest 3: 40 left a light wedge, 90 a dark one; 62 matches the frame shadow beside it
    return a;
}
static float win_radius() {
    static float r = [] { const char *e = getenv("DELAYUI_WIN_RADIUS"); return e ? float(atof(e)) : 22.f; }();
    return r;
}
// 0.3.0-6: an idle surface gives its shm buffers back (the compositor keeps its own copy); the next change
// allocates one again and repaints it whole. DELAYUI_IDLE_FREE_MS (default 3000, 0 = never).
struct IdleFree { uint64_t last = 0, queued = 0; int timer = 0; bool pending = false; };
static std::unordered_map<const ds::Surface *, IdleFree> &g_idle = *new std::unordered_map<const ds::Surface *, IdleFree>;   // never destroyed: a Surface held by an app global dies after us at exit
namespace ds { static void send_limits(const Surface *s, xdg_toplevel *top, int mw, int mh, int xw, int xh); }
static int idle_ms() {
    static int ms = [] { const char *e = getenv("DELAYUI_IDLE_FREE_MS"); return e ? atoi(e) : 3000; }();
    return ms;
}

namespace ds {

namespace {
void layer_configure(void *d, zwlr_layer_surface_v1 *, uint32_t serial, uint32_t w, uint32_t h) {
    static_cast<Surface *>(d)->on_configure(serial, w, h);
}
void layer_closed(void *d, zwlr_layer_surface_v1 *) { static_cast<Surface *>(d)->closed(); }
const zwlr_layer_surface_v1_listener layer_l = {layer_configure, layer_closed};

// xdg-shell toplevel (libdelayui windows)
void xs_configure(void *d, xdg_surface *, uint32_t serial) { static_cast<Surface *>(d)->on_xdg_configure(serial); }
const xdg_surface_listener xs_l = {xs_configure};
void top_configure(void *d, xdg_toplevel *, int32_t w, int32_t h, wl_array *states) {
    bool act = false, max = false, full = false, tiled = false;
    auto *p = static_cast<uint32_t *>(states->data);
    for (size_t i = 0; i < states->size / sizeof(uint32_t); i++) {
        if (p[i] == XDG_TOPLEVEL_STATE_ACTIVATED) act = true;
        else if (p[i] == XDG_TOPLEVEL_STATE_MAXIMIZED) max = true;
        else if (p[i] == XDG_TOPLEVEL_STATE_FULLSCREEN) full = true;
        else if (p[i] == XDG_TOPLEVEL_STATE_TILED_LEFT || p[i] == XDG_TOPLEVEL_STATE_TILED_RIGHT || p[i] == XDG_TOPLEVEL_STATE_TILED_TOP || p[i] == XDG_TOPLEVEL_STATE_TILED_BOTTOM) tiled = true;
    }
    g_tiled[static_cast<Surface *>(d)] = tiled;
    static_cast<Surface *>(d)->on_top_configure(w, h, act, max, full);
}
void top_close(void *d, xdg_toplevel *) { static_cast<Surface *>(d)->close_requested(); }
void top_bounds(void *d, xdg_toplevel *, int32_t w, int32_t h) {
    if (w <= 0 || h <= 0) return;
    Bounds &b = g_bounds[static_cast<Surface *>(d)];
    if (b.w != w || b.h != h) { b.w = w; b.h = h; b.fresh = true; }
}
void top_caps(void *, xdg_toplevel *, wl_array *) {}
const xdg_toplevel_listener top_l = {top_configure, top_close, top_bounds, top_caps};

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
    g_max.erase(this);
    g_bounds.erase(this);
    g_tiled.erase(this);
    g_normal.erase(this);
    g_want_max.erase(this);
    if (auto it = g_idle.find(this); it != g_idle.end()) { if (it->second.timer > 0) Loop::get().cancel(it->second.timer); g_idle.erase(it); }
    g_zoom.erase(this);
    if (frame_cb_) wl_callback_destroy(frame_cb_);   // no frame_done into a deleted surface (menus, popups)
    for (auto &b : buf_) free_buf(b);
    if (blur_) org_kde_kwin_blur_release(blur_);
    if (shadow_) org_kde_kwin_shadow_destroy(shadow_);
    if (frac_) wp_fractional_scale_v1_destroy(frac_);
    if (viewport_) wp_viewport_destroy(viewport_);
    if (auto it = g_inhibit.find(this); it != g_inhibit.end()) { if (it->second) zwp_keyboard_shortcuts_inhibitor_v1_destroy(it->second); g_inhibit.erase(it); }
    drop_toplevel();
    if (layer_) zwlr_layer_surface_v1_destroy(layer_);
    if (surf_) {
        Wl &w = Wl::get();
        if (w.pointer_focus == this) w.pointer_focus = nullptr;
        if (w.keyboard_focus == this) w.keyboard_focus = nullptr;
        wl_surface_destroy(surf_);
    }
    if (snap_) pixman_image_unref(snap_);
    if (configured_ || surf_) { pixman_region32_fini(&damage_); pixman_region32_fini(&snap_dirty_); }
}

void Surface::create() {
    Wl &w = Wl::get();
    surf_ = wl_compositor_create_surface(w.compositor);
    wl_surface_set_user_data(surf_, this);
    wl_surface_add_listener(surf_, &surf_l, this);
    pixman_region32_init(&damage_);
    pixman_region32_init(&snap_dirty_);
    for (auto &b : buf_) pixman_region32_init(&b.stale);
    if (auto it = g_inhibit.find(this); it != g_inhibit.end() && !it->second) { g_inhibit.erase(it); set_shortcuts_inhibit(true); }
    if (w.fractional && w.viewporter) {
        viewport_ = wp_viewporter_get_viewport(w.viewporter, surf_);
        frac_ = wp_fractional_scale_manager_v1_get_fractional_scale(w.fractional, surf_);
        wp_fractional_scale_v1_add_listener(frac_, &frac_l, this);
    } else if (spec_.output) {
        scale_ = float(spec_.output->scale);
    }
    if (spec_.toplevel) make_toplevel(); else make_layer();
}

void Surface::make_layer() {
    layer_ = zwlr_layer_shell_v1_get_layer_surface(Wl::get().layer_shell, surf_, spec_.output ? spec_.output->wl : nullptr,
                                                   uint32_t(spec_.layer), spec_.ns);
    zwlr_layer_surface_v1_add_listener(layer_, &layer_l, this);
}

// A full-output overlay has no preferred size. KWin can suggest the work area
// after the first buffer even when the client asked to cover the panels.
static const Output *overlay_output(const LayerSpec &s) {
    constexpr uint32_t all = LayerSpec::AnchorTop | LayerSpec::AnchorBottom | LayerSpec::AnchorLeft | LayerSpec::AnchorRight;
    if (s.layer != LayerSpec::Overlay || s.exclusive != -1 || s.anchor != all || s.width || s.height || !s.output)
        return nullptr;
    const auto &outputs = Wl::get().outputs;
    if (std::find(outputs.begin(), outputs.end(), s.output) == outputs.end()) return nullptr;
    return s.output->lw > 0 && s.output->lh > 0 ? s.output : nullptr;
}

void Surface::show() {
    if (mapped_ || want_map_) return;
    if (!surf_) create();
    if (spec_.toplevel) {
        if (!top_) make_toplevel();
        configured_ = false;
        want_map_ = true;
        wl_surface_commit(surf_);
        return;
    }
    if (!layer_) make_layer();   // a new layer surface each time: KWin stacks it above windows opened meanwhile
    uint32_t sw = uint32_t(spec_.width), sh = uint32_t(spec_.height), an = spec_.anchor;
    if (const auto *o = overlay_output(spec_)) {
        sw = uint32_t(o->lw);
        sh = uint32_t(o->lh);
        an = LayerSpec::AnchorTop | LayerSpec::AnchorLeft;
    }
    zwlr_layer_surface_v1_set_size(layer_, sw, sh);
    zwlr_layer_surface_v1_set_anchor(layer_, an);
    zwlr_layer_surface_v1_set_exclusive_zone(layer_, spec_.exclusive);
    zwlr_layer_surface_v1_set_margin(layer_, spec_.margin[0], spec_.margin[1], spec_.margin[2], spec_.margin[3]);
    zwlr_layer_surface_v1_set_keyboard_interactivity(layer_, uint32_t(spec_.keyboard));
    // no blur on llvmpipe / potato / saver: KWin pays for it in CPU every frame
    if (spec_.blur && Wl::get().blur && !blur_ && !theme::get().lite()) {
        blur_ = org_kde_kwin_blur_manager_create(Wl::get().blur, surf_);
        org_kde_kwin_blur_commit(blur_);   // no region = the whole surface
    }
    if (spec_.shadow && Wl::get().shadow && !shadow_ && !theme::get().lite()) make_shadow();
    // initial commit without a buffer: the compositor answers with configure, then we draw
    configured_ = false;
    want_map_ = true;
    wl_surface_commit(surf_);
}

void Surface::hide() {
    end_anim(false);   // a running open/close motion stops here; its done() does not run
    want_map_ = false;
    if (!mapped_) return;
    mapped_ = false;
    map_changed();
    wl_surface_attach(surf_, nullptr, 0, 0);
    wl_surface_commit(surf_);
    // S3: a re-mapped layer surface kept its old place in KWin's stack, under windows opened while it was hidden
    // (Control Center under "App support", the tray flyout not seen at all). Destroyed here, made again in show().
    if (layer_) { zwlr_layer_surface_v1_destroy(layer_); layer_ = nullptr; }
    // K15: a window hidden maximized comes back maximized over its normal size, not as a maximize-sized normal
    // window KWin can only put at the top left; the old state flags do not carry over to the new role object
    if (top_ && (maximized_ || fullscreen_)) {
        if (maximized_) g_want_max[this] = true;
        if (auto n = g_normal.find(this); n != g_normal.end()) { w_ = n->second.first; h_ = n->second.second; }
    }
    if (top_) maximized_ = fullscreen_ = activated_ = false;
    drop_toplevel();   // a window: show() makes a new role object (the compositor forgets it on unmap anyway)
    for (auto &b : buf_) pixman_region32_union_rect(&b.stale, &b.stale, 0, 0, uint32_t(bw_), uint32_t(bh_));
    idle_arm();
}

void Surface::release_buffers() {
    if (mapped_ && !spec_.static_content) return;
    for (auto &b : buf_) if (!b.busy || !mapped_) free_buf(b);
}

void Surface::set_size(int w, int h) {
    spec_.width = w;
    spec_.height = h;
    if (layer_) { zwlr_layer_surface_v1_set_size(layer_, uint32_t(w), uint32_t(h)); if (mapped_) wl_surface_commit(surf_); }
    if (top_ && mapped_) if (auto bi = g_bounds.find(this); bi != g_bounds.end()) { w = std::min(w, bi->second.w); h = std::min(h, bi->second.h); }
    // 0.3.0-9: a mapped window takes the new size itself (as Qt does): KWin sends no configure for it
    if (top_ && mapped_ && configured_ && !maximized_ && !fullscreen_ && w > 0 && h > 0 && (w != w_ || h != h_)) {
        w_ = w; h_ = h;
        resized();
        invalidate();
    }
}

// Commit one valid layout. In particular a dock changing between anchored
// edges and a fixed width must not present its old margins with a new anchor.
void Surface::set_layer_geometry(uint32_t a, int w, int h, int t, int r, int b, int l) {
    if (spec_.toplevel || w < 0 || h < 0) return;
    if (spec_.anchor == a && spec_.width == w && spec_.height == h &&
        spec_.margin[0] == t && spec_.margin[1] == r && spec_.margin[2] == b && spec_.margin[3] == l) return;
    spec_.anchor = a;
    spec_.width = w;
    spec_.height = h;
    spec_.margin[0] = t; spec_.margin[1] = r; spec_.margin[2] = b; spec_.margin[3] = l;
    if (!layer_) return;
    zwlr_layer_surface_v1_set_anchor(layer_, a);
    zwlr_layer_surface_v1_set_size(layer_, uint32_t(w), uint32_t(h));
    zwlr_layer_surface_v1_set_margin(layer_, t, r, b, l);
    if (mapped_) wl_surface_commit(surf_);
}

void Surface::set_margin(int t, int r, int b, int l) {
    spec_.margin[0] = t; spec_.margin[1] = r; spec_.margin[2] = b; spec_.margin[3] = l;
    if (layer_) { zwlr_layer_surface_v1_set_margin(layer_, t, r, b, l); if (mapped_) wl_surface_commit(surf_); }
}

void Surface::set_anchor(uint32_t a) {
    if (spec_.anchor == a) return;
    spec_.anchor = a;
    if (layer_) { zwlr_layer_surface_v1_set_anchor(layer_, a); if (mapped_) wl_surface_commit(surf_); }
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

void Surface::set_content_zoom(float z) { if (z == 1.f) g_zoom.erase(this); else g_zoom[this] = z; }
float Surface::content_zoom() const {
    if (g_zoom.empty()) return 1.f;
    auto it = g_zoom.find(this);
    return it == g_zoom.end() ? 1.f : it->second;
}

void Surface::invalidate(const Rect &r) {
    if (!surf_ || r.empty()) return;
    float s = scale_ * content_zoom();
    int x0 = int(std::floor(r.x * s)) - 1, y0 = int(std::floor(r.y * s)) - 1;
    int x1 = int(std::ceil((r.x + r.w) * s)) + 1, y1 = int(std::ceil((r.y + r.h) * s)) + 1;
    pixman_region32_union_rect(&damage_, &damage_, x0, y0, uint32_t(x1 - x0), uint32_t(y1 - y0));
    queue_render();
}

void Surface::queue_render() {
    // a key press or a click draws at once even while the last frame is still on screen (S2: 12 ms -> paint
    // time); animation ticks and pointer motion wait for the frame callback as before
    if (render_queued_ || !configured_ || (frame_pending_ && !g_input_urgent)) return;
    render_queued_ = true;
    // A dismissed popup can disappear (and even reuse its address) before this runs.
    static uint64_t serial = 0;
    const uint64_t ticket = g_idle[this].queued = ++serial;
    Loop::get().defer([this, ticket] {
        auto it = g_idle.find(this);
        if (it == g_idle.end() || it->second.queued != ticket) return;
        render_queued_ = false;
        render();
    });
}

void Surface::on_configure(uint32_t serial, uint32_t w, uint32_t h) {
    if (layer_) {
        zwlr_layer_surface_v1_ack_configure(layer_, serial);
        if (const auto *o = overlay_output(spec_)) {
            w = uint32_t(o->lw);
            h = uint32_t(o->lh);
        }
    } else if (xsurf_) xdg_surface_ack_configure(xsurf_, serial);
    // a window keeps its size when the compositor leaves it to us (0)
    int nw = w ? int(w) : (spec_.toplevel && w_ ? w_ : spec_.width), nh = h ? int(h) : (spec_.toplevel && h_ ? h_ : spec_.height);
    bool changed = nw != w_ || nh != h_;
    w_ = nw; h_ = nh;
    configured_ = true;
    if (!want_map_) return;
    bool first = !mapped_;
    mapped_ = true;
    if (first || !spec_.toplevel) map_changed();   // layer surfaces: every configure, as before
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

// DELAYUI_FIRST_FRAME_LOG: the wall clock (ns) when the first frame of this process was shown, and the ms since
// libdelayui was loaded (a launcher subtracts its own exec time: start-up measurement); "exit" ends the process there
static const timespec g_load_ts = [] { timespec t{}; clock_gettime(CLOCK_REALTIME, &t); return t; }();
static std::vector<std::function<void()>> &g_after_ff = *new std::vector<std::function<void()>>;
static bool g_ff_done = false, g_ff_queued = false;
static int g_ff_timer = -1;
static void run_after_first_frame() {
    if (g_ff_done) return;
    g_ff_done = true;
    if (g_ff_timer > 0) { Loop::get().cancel(g_ff_timer); g_ff_timer = -1; }
    auto v = std::move(g_after_ff);
    g_after_ff.clear();
    for (auto &f : v) f();
}
static void first_frame_log() {
    if (!g_ff_done && !g_ff_queued) {
        g_ff_queued = true;
        Loop::get().defer(run_after_first_frame);
    }
    static bool done = false;
    const char *e = getenv("DELAYUI_FIRST_FRAME_LOG");
    if (done || !e) return;
    done = true;
    timespec t{}; clock_gettime(CLOCK_REALTIME, &t);
    long long ns = (long long)t.tv_sec * 1000000000LL + t.tv_nsec, l = (long long)g_load_ts.tv_sec * 1000000000LL + g_load_ts.tv_nsec;
    std::fprintf(stderr, "delayui-first-frame %lld load+%.1fms\n", ns, double(ns - l) / 1e6);
    if (!strcmp(e, "exit")) _exit(0);
}

void Surface::on_frame(wl_callback *cb) {
    wl_callback_destroy(cb);
    first_frame_log();
    if (cb != frame_cb_) return;   // superseded by a later commit: only the newest one paces animation
    frame_cb_ = nullptr;
    frame_pending_ = false;
    if (animating()) invalidate();
    if (anim_.kind != Motion::None) { render(); return; }
    if (pixman_region32_not_empty(&damage_)) render();
    else if (spec_.static_content) for (auto &x : buf_) if (!x.busy) free_buf(x);   // released before the frame came
}

void Surface::on_release(wl_buffer *b) {
    for (auto &x : buf_) if (x.wl == b) x.busy = false;
    if (auto it = g_idle.find(this); it != g_idle.end() && it->second.pending && idle_now()) { it->second.pending = false; for (auto &x : buf_) if (x.wl == b) free_buf(x); return; }
    if (frame_pending_ && !frame_cb_) { frame_pending_ = false; render(); return; }   // waited for a free buffer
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
    if (anim_.kind != Motion::None) { if (!frame_pending_) render_anim(); return; }   // one commit per frame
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
    // stale parts noted while the buffer was bigger (before a scale change, at hide()) reach past the new size:
    // pixman_fill wrote outside the buffer and the shell crashed on a scale change (global retest K4 at 200 %)
    pixman_region32_intersect_rect(&b->stale, &b->stale, 0, 0, uint32_t(std::min(bw_, pixman_image_get_width(b->img))),
                                   uint32_t(std::min(bh_, pixman_image_get_height(b->img))));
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
    // 0.3.0-14: a framed window's bottom corners are as round as the frame's top ones (the pixels repainted now)
    if (top_ && deco_ && !maximized_ && !fullscreen_ && win_radius() > 0) {
        int R = int(std::lround(win_radius() * scale_));
        if (R > 0 && R * 2 <= bw_ && R <= bh_ && ext.y2 > bh_ - R) {
            auto *px = static_cast<uint32_t *>(b->data);
            int stride = bw_;
            float rf = float(R);
            for (int y = bh_ - R; y < bh_; y++) {
                float dy = float(y) + .5f - float(bh_ - R);
                for (int side = 0; side < 2; side++)
                    for (int i = 0; i < R; i++) {
                        int x = side ? bw_ - R + i : i;
                        float dx = side ? float(i) + .5f : rf - float(i) - .5f;
                        float cov = std::clamp(rf - std::sqrt(dx * dx + dy * dy) + .5f, 0.f, 1.f);
                        if (cov >= 1.f || !pixman_region32_contains_point(&b->stale, x, y, nullptr)) continue;
                        uint32_t &p = px[size_t(y) * size_t(stride) + size_t(x)];
                        // K17: outside the curve the frame's shadow would be (the decoration never paints the client
                        // rectangle, so its shadow has a square hole here): a little black instead of a clear wedge
                        uint32_t k = uint32_t(cov * 256.f), sh = uint32_t(float(corner_shade()) * (1.f - cov));
                        p = ((((p >> 24) * k >> 8) + sh) << 24) | ((((p >> 16) & 255) * k >> 8) << 16) | ((((p >> 8) & 255) * k >> 8) << 8) | ((p & 255) * k >> 8);
                    }
            }
        }
    }
    pixman_region32_clear(&b->stale);

    wl_surface_attach(surf_, b->wl, 0, 0);
    boxes = pixman_region32_rectangles(&damage_, &nbox);
    for (int i = 0; i < nbox; i++)
        wl_surface_damage_buffer(surf_, boxes[i].x1, boxes[i].y1, boxes[i].x2 - boxes[i].x1, boxes[i].y2 - boxes[i].y1);
    pixman_region32_clear(&damage_);
    if (viewport_) wp_viewport_set_destination(viewport_, w_, h_);
    else wl_surface_set_buffer_scale(surf_, int(scale_));
    if (frame_cb_) wl_callback_destroy(frame_cb_);   // a new commit supersedes the older callback
    frame_cb_ = wl_surface_frame(surf_);
    wl_callback_add_listener(frame_cb_, &frame_l, this);
    frame_pending_ = true;
    b->busy = true;
    wl_surface_commit(surf_);
    wl_display_flush(Wl::get().display);
    perf_report("commit");
    idle_arm();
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

// ---------------------------------------------------------------- placement + PW-04..06 motion
namespace ds {
Rect Surface::placed() const {
    Output *o = shown_on();
    float ow = o ? float(o->lw ? o->lw : o->width / std::max(1, o->scale)) : 0;
    float oh = o ? float(o->lh ? o->lh : o->height / std::max(1, o->scale)) : 0;
    float w = float(spec_.width ? spec_.width : w_), h = float(spec_.height ? spec_.height : h_);
    const int *m = spec_.margin;
    uint32_t a = spec_.anchor;
    bool L = a & LayerSpec::AnchorLeft, R = a & LayerSpec::AnchorRight;
    bool T = a & LayerSpec::AnchorTop, B = a & LayerSpec::AnchorBottom;
    if (L && R && !spec_.width) w = ow - float(m[1] + m[3]);
    if (T && B && !spec_.height) h = oh - float(m[0] + m[2]);
    float x = L && !R ? float(m[3]) : R && !L ? ow - w - float(m[1]) : L && R ? float(m[3]) + (ow - float(m[1] + m[3]) - w) / 2 : (ow - w) / 2;
    float y = T && !B ? float(m[0]) : B && !T ? oh - h - float(m[2]) : T && B ? float(m[0]) + (oh - float(m[0] + m[2]) - h) / 2 : (oh - h) / 2;
    return {x, y, w, h};
}

void Surface::animate(Motion kind, bool closing, float ox, float oy, std::function<void()> done) {
    end_anim(false);
    if (kind == Motion::None || theme::get().motion <= 0 || !surf_ || !want_map_) { if (done) done(); return; }
    anim_.kind = kind;
    anim_.closing = closing;
    anim_.t0 = 0;
    anim_.ox = ox;
    anim_.oy = oy;
    anim_.done = std::move(done);
    drop_shadow();   // KWin draws it at full strength around a fading or scaling panel: a dark box for ~0.1 s
    if (mapped_ && configured_) queue_render();   // an opening popup draws its first frame at configure
}

void Surface::end_anim(bool run_done) {
    if (anim_.kind == Motion::None) return;
    anim_.kind = Motion::None;
    if (snap_) { pixman_image_unref(snap_); snap_ = nullptr; }
    pixman_region32_clear(&snap_dirty_);
    auto d = std::move(anim_.done);
    anim_.done = nullptr;
    if (!anim_.closing && mapped_) invalidate();   // the real content goes back into the buffers
    if (!anim_.closing && mapped_ && spec_.shadow && Wl::get().shadow && !shadow_ && !theme::get().lite()) make_shadow();
    if (run_done && d) d();
}

void Surface::render_anim() {
    using namespace theme;
    bw_ = int(std::lround(w_ * scale_));
    bh_ = int(std::lround(h_ * scale_));
    if (!snap_ || pixman_image_get_width(snap_) != bw_ || pixman_image_get_height(snap_) != bh_) {
        if (snap_) pixman_image_unref(snap_);
        snap_ = pixman_image_create_bits(PIXMAN_a8r8g8b8, bw_, bh_, nullptr, 0);   // zeroed by pixman
        if (!snap_) { end_anim(true); return; }
        pixman_region32_union_rect(&snap_dirty_, &snap_dirty_, 0, 0, uint32_t(bw_), uint32_t(bh_));
    }
    pixman_region32_union(&snap_dirty_, &snap_dirty_, &damage_);
    pixman_region32_clear(&damage_);
    pixman_region32_intersect_rect(&snap_dirty_, &snap_dirty_, 0, 0, uint32_t(bw_), uint32_t(bh_));
    Buf *b = take_buffer();
    if (!b) { frame_pending_ = true; return; }   // on_release draws again
    pixman_color_t z{0, 0, 0, 0};
    if (pixman_region32_not_empty(&snap_dirty_)) {   // the content changed (or first frame): paint it once
        Canvas c(snap_, scale_);
        c.clip(&snap_dirty_);
        int nbox;
        pixman_box32_t *boxes = pixman_region32_rectangles(&snap_dirty_, &nbox);
        pixman_image_fill_boxes(PIXMAN_OP_SRC, snap_, &z, nbox, boxes);
        pixman_box32_t ext = *pixman_region32_extents(&snap_dirty_);
        paint(c, Rect{ext.x1 / scale_, ext.y1 / scale_, (ext.x2 - ext.x1) / scale_, (ext.y2 - ext.y1) / scale_});
        c.clip(nullptr);
        pixman_region32_clear(&snap_dirty_);
    }
    uint64_t now = Loop::now_us();
    if (!anim_.t0) anim_.t0 = now;
    float ms = float(now - anim_.t0) / 1000.f;
    // test hook: DELAY_SHELL_ANIM_HOLD=<ms> freezes every motion at that time (screenshots of a mid frame)
    static const char *hold = getenv("DELAY_SHELL_ANIM_HOLD");
    if (hold) ms = std::min(ms, float(atof(hold)));
    const auto &t = theme::get();
    auto prog = [&](int base) { float d = float(t.ms(base)); return d <= 0 ? 1.f : std::min(1.f, ms / d); };
    bool origin = anim_.ox >= 0 && anim_.oy >= 0;
    float op = 1, sx = 1, sy = 1, dy = 0, p = 1;
    switch (anim_.kind) {
    case Motion::Pop:
        if (!anim_.closing) {
            p = prog(theme::T::popMs);
            float e = ease_pop(p);
            op = e; sx = sy = origin ? .9f + .1f * e : .96f + .04f * e; dy = origin ? 0 : 8 * (1 - e);
        } else { p = prog(theme::T::closeMs); float e = ease_pop(p); op = 1 - e; sx = sy = 1 - .03f * e; }
        break;
    case Motion::Slide:
        if (!anim_.closing) { p = prog(180); float e = ease_pop(p); op = e; dy = 40 * (1 - e); }
        else { p = prog(theme::T::closeMs); op = 1 - ease_pop(p); }
        break;
    case Motion::Fade:
        p = prog(anim_.closing ? theme::T::closeMs : 150);
        op = anim_.closing ? 1 - ease_pop(p) : ease_pop(p);
        break;
    case Motion::Island:
        if (!anim_.closing) { p = prog(theme::T::islandMs); sx = .6f + .4f * out_back(p, .9f); op = ease_out(prog(220)); }
        else { p = prog(200); float e = ease_out(p); sx = 1 - .4f * e; op = 1 - e; }
        break;
    case Motion::None: break;
    }
    float ox = origin ? std::clamp(anim_.ox, 0.f, float(w_)) : float(w_) / 2;
    float oy = origin ? std::clamp(anim_.oy, 0.f, float(h_)) : float(h_) / 2;
    pixman_box32_t full{0, 0, bw_, bh_};
    pixman_image_fill_boxes(PIXMAN_OP_SRC, b->img, &z, 1, &full);
    if (op > .002f) {
        // destination → source: src = (dst − c − d) / s + c, in device pixels
        double cx = double(ox * scale_), cy = double(oy * scale_), ddy = double(dy * scale_);
        pixman_transform tr;
        pixman_transform_init_identity(&tr);
        tr.matrix[0][0] = pixman_double_to_fixed(1.0 / double(sx));
        tr.matrix[0][2] = pixman_double_to_fixed(cx - cx / double(sx));
        tr.matrix[1][1] = pixman_double_to_fixed(1.0 / double(sy));
        tr.matrix[1][2] = pixman_double_to_fixed(cy - (cy + ddy) / double(sy));
        pixman_image_set_transform(snap_, &tr);
        bool exact = sx == 1 && sy == 1 && ddy == std::floor(ddy);
        pixman_image_set_filter(snap_, exact ? PIXMAN_FILTER_NEAREST : PIXMAN_FILTER_BILINEAR, nullptr, 0);
        pixman_color_t mc{0, 0, 0, uint16_t(std::lround(std::min(1.f, op) * 65535))};
        pixman_image_t *mask = op < 1 ? pixman_image_create_solid_fill(&mc) : nullptr;
        pixman_image_composite32(PIXMAN_OP_OVER, snap_, mask, b->img, 0, 0, 0, 0, 0, 0, bw_, bh_);
        if (mask) pixman_image_unref(mask);
        pixman_image_set_transform(snap_, nullptr);
    }
    // both buffers hold a transformed frame, not the content: repainted in full after the animation
    for (auto &x : buf_) if (x.img) pixman_region32_union_rect(&x.stale, &x.stale, 0, 0, uint32_t(bw_), uint32_t(bh_));
    wl_surface_attach(surf_, b->wl, 0, 0);
    wl_surface_damage_buffer(surf_, 0, 0, bw_, bh_);
    if (viewport_) wp_viewport_set_destination(viewport_, w_, h_);
    else wl_surface_set_buffer_scale(surf_, int(scale_));
    if (frame_cb_) wl_callback_destroy(frame_cb_);   // a new commit supersedes the older callback
    frame_cb_ = wl_surface_frame(surf_);
    wl_callback_add_listener(frame_cb_, &frame_l, this);
    frame_pending_ = true;
    b->busy = true;
    wl_surface_commit(surf_);
    wl_display_flush(Wl::get().display);
    if (p >= 1) end_anim(true);
}
} // namespace ds

namespace ds {
void Surface::set_keyboard(LayerSpec::Keyboard k) {
    spec_.keyboard = k;
    if (!layer_) return;
    zwlr_layer_surface_v1_set_keyboard_interactivity(layer_, uint32_t(k));
    wl_surface_commit(surf_);
    wl_display_flush(Wl::get().display);
}
} // namespace ds

namespace ds {
void Surface::grab_keyboard() {
    if (!layer_ || !mapped_ || spec_.keyboard == LayerSpec::KbNone) return;
    zwlr_layer_surface_v1_set_keyboard_interactivity(layer_, uint32_t(LayerSpec::KbExclusive));
    wl_surface_commit(surf_);
    Loop::get().after(30, [this] {   // the compositor has moved the focus; on-demand again (clicks elsewhere work)
        if (!layer_) return;
        zwlr_layer_surface_v1_set_keyboard_interactivity(layer_, uint32_t(spec_.keyboard));
        wl_surface_commit(surf_);
    });
}
} // namespace ds

// PW-02: the dialog shadow KWin draws around popups (the QML popups kept the desktop theme's frame only for it).
// Eight pieces of one soft shadow image, made once and shared by every surface (≈ 37 KB of shm).
namespace ds {
namespace {
constexpr int kT = 48;                                 // tile size
constexpr int kL = 30, kR = 30, kTop = 24, kBot = 36;  // how far it reaches outside the surface
wl_buffer *g_sh[8];                                    // left, top_left, top, top_right, right, bottom_right, bottom, bottom_left
bool g_sh_made = false;

wl_buffer *sh_piece(const uint32_t *img, int iw, int x0, int y0, int w, int h) {
    size_t size = size_t(w) * size_t(h) * 4;
    int fd = memfd_create("delay-shadow", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, off_t(size)) < 0) { if (fd >= 0) close(fd); return nullptr; }
    void *p = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) { close(fd); return nullptr; }
    auto *d = static_cast<uint32_t *>(p);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) d[y * w + x] = img[(y0 + y) * iw + x0 + x];
    munmap(p, size);
    wl_shm_pool *pool = wl_shm_create_pool(Wl::get().shm, fd, int32_t(size));
    wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, w, h, w * 4, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    return b;
}

void make_pieces() {
    g_sh_made = true;
    const int n = 2 * kT + 1;
    std::vector<uint32_t> img(size_t(n * n));
    // the "window" inside the image, the shadow source a little lower and narrower than it
    float x0 = kL + 2, x1 = float(n - kR) - 2, y0 = kTop + 4, y1 = float(n - kBot) + 2, rad = 20, sigma = 11;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            float px = x + .5f, py = y + .5f;
            float qx = std::max({x0 + rad - px, 0.f, px - (x1 - rad)}), qy = std::max({y0 + rad - py, 0.f, py - (y1 - rad)});
            float d = std::sqrt(qx * qx + qy * qy) - rad;   // signed distance to the rounded rect (outside > 0)
            float a = .30f * (d <= 0 ? 1.f : std::exp(-d * d / (2 * sigma * sigma)));
            uint32_t A = uint32_t(a * 255 + .5f);
            img[size_t(y * n + x)] = A << 24;   // black, premultiplied
        }
    const uint32_t *I = img.data();
    g_sh[0] = sh_piece(I, n, 0, kT, kT, 1);           // left
    g_sh[1] = sh_piece(I, n, 0, 0, kT, kT);           // top left
    g_sh[2] = sh_piece(I, n, kT, 0, 1, kT);           // top
    g_sh[3] = sh_piece(I, n, kT + 1, 0, kT, kT);      // top right
    g_sh[4] = sh_piece(I, n, kT + 1, kT, kT, 1);      // right
    g_sh[5] = sh_piece(I, n, kT + 1, kT + 1, kT, kT); // bottom right
    g_sh[6] = sh_piece(I, n, kT, kT + 1, 1, kT);      // bottom
    g_sh[7] = sh_piece(I, n, 0, kT + 1, kT, kT);      // bottom left
}
} // namespace

void Surface::drop_shadow() {
    if (!shadow_) return;
    org_kde_kwin_shadow_manager_unset(Wl::get().shadow, surf_);   // applied with the next commit
    org_kde_kwin_shadow_destroy(shadow_);
    shadow_ = nullptr;
}

void Surface::make_shadow() {
    if (!g_sh_made) make_pieces();
    for (auto *b : g_sh) if (!b) return;
    shadow_ = org_kde_kwin_shadow_manager_create(Wl::get().shadow, surf_);
    org_kde_kwin_shadow_attach_left(shadow_, g_sh[0]);
    org_kde_kwin_shadow_attach_top_left(shadow_, g_sh[1]);
    org_kde_kwin_shadow_attach_top(shadow_, g_sh[2]);
    org_kde_kwin_shadow_attach_top_right(shadow_, g_sh[3]);
    org_kde_kwin_shadow_attach_right(shadow_, g_sh[4]);
    org_kde_kwin_shadow_attach_bottom_right(shadow_, g_sh[5]);
    org_kde_kwin_shadow_attach_bottom(shadow_, g_sh[6]);
    org_kde_kwin_shadow_attach_bottom_left(shadow_, g_sh[7]);
    org_kde_kwin_shadow_set_left_offset(shadow_, wl_fixed_from_int(kL));
    org_kde_kwin_shadow_set_top_offset(shadow_, wl_fixed_from_int(kTop));
    org_kde_kwin_shadow_set_right_offset(shadow_, wl_fixed_from_int(kR));
    org_kde_kwin_shadow_set_bottom_offset(shadow_, wl_fixed_from_int(kBot));
    org_kde_kwin_shadow_commit(shadow_);
}
} // namespace ds

// ---------------------------------------------------------------- xdg-shell toplevel (libdelayui windows)
namespace ds {
void Surface::make_toplevel() {
    Wl &w = Wl::get();
    if (!w.wm_base) return;
    xsurf_ = xdg_wm_base_get_xdg_surface(w.wm_base, surf_);
    xdg_surface_add_listener(xsurf_, &xs_l, this);
    top_ = xdg_surface_get_toplevel(xsurf_);
    xdg_toplevel_add_listener(top_, &top_l, this);
    if (!spec_.title.empty()) xdg_toplevel_set_title(top_, spec_.title.c_str());
    if (!spec_.app_id.empty()) xdg_toplevel_set_app_id(top_, spec_.app_id.c_str());
    if (auto it = g_max.find(this); it != g_max.end()) send_limits(this, top_, spec_.min_w, spec_.min_h, it->second.first, it->second.second);
    else if (spec_.min_w > 0 || spec_.min_h > 0) xdg_toplevel_set_min_size(top_, spec_.min_w, spec_.min_h);
    if (parent_ && parent_->top_) xdg_toplevel_set_parent(top_, parent_->top_);
    if (g_want_max.erase(this)) xdg_toplevel_set_maximized(top_);   // before the first commit: opens maximized
    // the DelayOS title bar is the KWin decoration (DelayUI TWindow does the same through Qt)
    if (w.decoration) {
        deco_ = zxdg_decoration_manager_v1_get_toplevel_decoration(w.decoration, top_);
        zxdg_toplevel_decoration_v1_set_mode(deco_, ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
    }
}

void Surface::drop_toplevel() {
    if (deco_) { zxdg_toplevel_decoration_v1_destroy(deco_); deco_ = nullptr; }
    if (top_) { xdg_toplevel_destroy(top_); top_ = nullptr; }
    if (xsurf_) { xdg_surface_destroy(xsurf_); xsurf_ = nullptr; }
}

void Surface::on_top_configure(int w, int h, bool act, bool max, bool full) {
    pend_w_ = w; pend_h_ = h;
    pend_act_ = act; pend_max_ = max; pend_full_ = full;
}

void Surface::on_xdg_configure(uint32_t serial) {
    bool st = pend_act_ != activated_ || pend_max_ != maximized_ || pend_full_ != fullscreen_;
    bool was_big = maximized_ || fullscreen_;
    activated_ = pend_act_; maximized_ = pend_max_; fullscreen_ = pend_full_;
    int w = pend_w_, h = pend_h_;
    // K15: restored with 0 x 0 ("your choice"): the size it had before, not the maximized one
    if (was_big && !pend_max_ && !pend_full_)
        if (auto n = g_normal.find(this); n != g_normal.end()) { if (!w) w = n->second.first; if (!h) h = n->second.second; }
    // G14 (final ISO retest 3): KWin sends configure_bounds only with the first configure, not after a scale change
    // (100 % -> 150 %: the work area went from 1280x708 to 853x441 and Settings kept its minimum 1000x520, larger
    // than the screen). A maximized size is the work area itself: it becomes the bounds, so the minimum is lowered
    // and the window takes that size.
    if (pend_max_ && w > 0 && h > 0) {
        Bounds &b = g_bounds[this];
        if (b.w != w || b.h != h) { b.w = w; b.h = h; b.fresh = true; }
    }
    int mw = spec_.min_w, mh = spec_.min_h;
    if (auto bi = g_bounds.find(this); bi != g_bounds.end()) {
        Bounds &b = bi->second;
        mw = std::min(mw, b.w); mh = std::min(mh, b.h);
        // our own size (0 from the compositor) is held inside the work area
        if (!pend_max_ && !pend_full_) {
            int ow = spec_.toplevel && w_ ? w_ : spec_.width, oh = spec_.toplevel && h_ ? h_ : spec_.height;
            // G14: also a size KWin hands back after a scale change (the window kept its old logical size); a size
            // KWin chose that fits its own area (a tile) is left alone
            if (w ? w > b.w : ow > b.w) w = b.w;
            if (h ? h > b.h : oh > b.h) h = b.h;
        }
        if (b.fresh) {
            b.fresh = false;
            // always: a larger area (150 % back to 100 %) gives the window its own minimum again
            { auto it = g_max.find(this); send_limits(this, top_, spec_.min_w, spec_.min_h, it == g_max.end() ? 0 : it->second.first, it == g_max.end() ? 0 : it->second.second); }
        }
    }
    if (w > 0 && mw > 0 && w < mw) w = mw;
    if (h > 0 && mh > 0 && h < mh) h = mh;
    if (auto it = g_max.find(this); it != g_max.end()) {
        if (w > 0 && it->second.first > 0 && w > it->second.first) w = it->second.first;
        if (h > 0 && it->second.second > 0 && h > it->second.second) h = it->second.second;
    }
    on_configure(serial, uint32_t(std::max(0, w)), uint32_t(std::max(0, h)));
    if (!maximized_ && !fullscreen_ && w_ > 0 && h_ > 0) g_normal[this] = {w_, h_};
    if (st) state_changed();
}

void Surface::set_title(const std::string &t) {
    spec_.title = t;
    if (top_) xdg_toplevel_set_title(top_, t.c_str());
}

// min and max go out together in one commit, a max below the min raised to it: xdg-shell kills the
// connection (invalid_size) when a commit carries min > max (S3: growing a dialog min-then-max)
static void send_limits(const Surface *s, xdg_toplevel *top, int mw, int mh, int xw, int xh) {
    mw = std::max(0, mw); mh = std::max(0, mh);
    if (auto bi = g_bounds.find(s); bi != g_bounds.end()) { mw = std::min(mw, bi->second.w); mh = std::min(mh, bi->second.h); }
    xw = std::max(0, xw); xh = std::max(0, xh);
    if (xw > 0 && xw < mw) xw = mw;
    if (xh > 0 && xh < mh) xh = mh;
    xdg_toplevel_set_max_size(top, xw, xh);
    xdg_toplevel_set_min_size(top, mw, mh);
}

void Surface::set_min_size(int w, int h) {
    spec_.min_w = w; spec_.min_h = h;
    if (top_) {
        auto it = g_max.find(this);
        send_limits(this, top_, w, h, it == g_max.end() ? 0 : it->second.first, it == g_max.end() ? 0 : it->second.second);
        if (mapped_) wl_surface_commit(surf_);
    }
}

void Surface::set_max_size(int w, int h) {
    if (w <= 0 && h <= 0) g_max.erase(this); else g_max[this] = {std::max(0, w), std::max(0, h)};
    if (top_) { send_limits(this, top_, spec_.min_w, spec_.min_h, w, h); if (mapped_) wl_surface_commit(surf_); }
}

void Surface::set_maximized(bool on) {
    if (!top_) { if (on) g_want_max[this] = true; else g_want_max.erase(this); return; }
    if (on) xdg_toplevel_set_maximized(top_); else xdg_toplevel_unset_maximized(top_);
}

void Surface::set_fullscreen(bool on) {
    if (!top_) return;
    if (on) xdg_toplevel_set_fullscreen(top_, nullptr); else xdg_toplevel_unset_fullscreen(top_);
}

void Surface::minimize() { if (top_) xdg_toplevel_set_minimized(top_); }

void Surface::set_parent(Surface *p) {
    parent_ = p;
    if (top_) xdg_toplevel_set_parent(top_, p && p->top_ ? p->top_ : nullptr);
}
} // namespace ds

// ---------------------------------------------------------------- 0.3.0-6: idle surfaces free their shm
namespace ds {
bool Surface::idle_now() const {
    auto it = g_idle.find(this);
    if (it == g_idle.end() || idle_ms() <= 0) return false;
    if (anim_.kind != Motion::None || render_queued_ || pixman_region32_not_empty(&damage_)) return false;
    if (mapped_ && const_cast<Surface *>(this)->animating()) return false;
    return Loop::now_us() - it->second.last >= uint64_t(idle_ms()) * 1000;
}

void Surface::idle_arm() {
    if (idle_ms() <= 0) return;
    IdleFree &s = g_idle[this];
    s.last = Loop::now_us();
    s.pending = false;
    if (s.timer <= 0) s.timer = Loop::get().after(idle_ms(), [this] { idle_fire(); });
}

void Surface::idle_fire() {
    auto it = g_idle.find(this);
    if (it == g_idle.end()) return;
    IdleFree &s = it->second;
    s.timer = 0;
    uint64_t gone = (Loop::now_us() - s.last) / 1000;
    if (gone < uint64_t(idle_ms())) { s.timer = Loop::get().after(int(uint64_t(idle_ms()) - gone), [this] { idle_fire(); }); return; }
    if (!idle_now()) { idle_arm(); return; }   // still moving: look again later
    bool held = false;
    for (auto &x : buf_) { if (!x.busy) free_buf(x); else held = true; }
    s.pending = held;   // the compositor still holds the shown one: on_release frees it
}
} // namespace ds

namespace ds {
void Surface::set_shortcuts_inhibit(bool on) {
    auto it = g_inhibit.find(this);
    if (!on) {
        if (it != g_inhibit.end()) { if (it->second) zwp_keyboard_shortcuts_inhibitor_v1_destroy(it->second); g_inhibit.erase(it); }
        return;
    }
    if (it != g_inhibit.end()) return;
    Wl &w = Wl::get();
    if (!g_shortcuts_inhibit || !w.seat) { LOGD("surface: no keyboard shortcuts inhibit"); return; }
    g_inhibit[this] = surf_ ? zwp_keyboard_shortcuts_inhibit_manager_v1_inhibit_shortcuts(g_shortcuts_inhibit, surf_, w.seat) : nullptr;
}
}

namespace ds {
void Surface::after_first_frame(std::function<void()> f) {
    if (g_ff_done) { Loop::get().defer(std::move(f)); return; }
    if (g_after_ff.empty() && !g_ff_queued)
        g_ff_timer = Loop::get().after(300, [] { g_ff_timer = -1; run_after_first_frame(); });
    g_after_ff.push_back(std::move(f));
}
}
