// 하는 일: 바탕 화면 빈 곳을 끌 때 보이는 선택 상자 (Windows 의 파란 상자).
//          화면 크기 버퍼를 만들지 않아요: 1x1 픽셀 공유 메모리 버퍼(4바이트) 하나를 wp_viewport 로 상자 크기만큼
//          늘려서 보여 주는 작은 layer 표면이에요. 그래서 끄는 동안 드는 메모리는 버퍼 한 쪽(4 KB)과 프록시 몇 개뿐이고,
//          그리기(paint)도 없어요. 마우스가 초당 수천 번 움직여도 화면 프레임마다 한 번만 크기를 보내요.
//          입력 영역이 비어 있어서 포인터·키보드는 받지 않아요.
// 부르는 곳: desktop/icons.cpp (empty_motion / empty_release).
#include "desktop/desktop.h"
#include "core/loop.h"
#include "ui/theme.h"
#include "wl/protocols.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <sys/mman.h>
#include <unistd.h>

namespace ds::desktop::band {
namespace {
struct State {
    wl_surface *surf = nullptr;
    zwlr_layer_surface_v1 *layer = nullptr;
    wp_viewport *vp = nullptr;
    wl_buffer *buf = nullptr;
    wl_callback *frame = nullptr;      // the frame the last geometry was sent for
    bool configured = false, dirty = false;
    int x = 0, y = 0, w = 1, h = 1;    // output-logical
    uint64_t sent_us = 0;
};
State g;

void apply();

void frame_done(void *, wl_callback *cb, uint32_t) {
    if (g.frame == cb) g.frame = nullptr;
    wl_callback_destroy(cb);
    if (g.dirty && g.surf) apply();
}
const wl_callback_listener frame_l = {frame_done};

// one commit: the layer geometry and the stretched size together
void apply() {
    g.dirty = false;
    zwlr_layer_surface_v1_set_size(g.layer, uint32_t(g.w), uint32_t(g.h));
    zwlr_layer_surface_v1_set_margin(g.layer, g.y, 0, 0, g.x);
    wp_viewport_set_destination(g.vp, g.w, g.h);
    if (g.frame) wl_callback_destroy(g.frame);
    g.frame = wl_surface_frame(g.surf);
    wl_callback_add_listener(g.frame, &frame_l, nullptr);
    wl_surface_commit(g.surf);
    g.sent_us = Loop::now_us();
}

void layer_configure(void *, zwlr_layer_surface_v1 *l, uint32_t serial, uint32_t, uint32_t) {
    if (l != g.layer) return;
    zwlr_layer_surface_v1_ack_configure(l, serial);
    if (!g.configured) {
        g.configured = true;
        wl_surface_attach(g.surf, g.buf, 0, 0);
        wl_surface_damage(g.surf, 0, 0, INT32_MAX, INT32_MAX);
        apply();
    } else {
        wl_surface_commit(g.surf);   // the answer to our own set_size
    }
}
void layer_closed(void *, zwlr_layer_surface_v1 *l) { if (l == g.layer) hide(); }
const zwlr_layer_surface_v1_listener layer_l = {layer_configure, layer_closed};

// the only pixel: the accent colour, translucent (premultiplied ARGB)
wl_buffer *pixel() {
    int fd = memfd_create("delay-shell-band", MFD_CLOEXEC);
    if (fd < 0) return nullptr;
    wl_buffer *b = nullptr;
    if (ftruncate(fd, 4) == 0) {
        void *p = mmap(nullptr, 4, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (p != MAP_FAILED) {
            Color c = theme::get().accent;
            uint32_t a = 80;   // ~31 %
            uint32_t v = a << 24 | (c.r * a / 255) << 16 | (c.g * a / 255) << 8 | (c.b * a / 255);
            *static_cast<uint32_t *>(p) = v;
            munmap(p, 4);
            wl_shm_pool *pool = wl_shm_create_pool(Wl::get().shm, fd, 4);
            b = wl_shm_pool_create_buffer(pool, 0, 1, 1, 4, WL_SHM_FORMAT_ARGB8888);
            wl_shm_pool_destroy(pool);
        }
    }
    close(fd);
    return b;
}

bool create(Output *o) {
    Wl &w = Wl::get();
    if (!o || !w.viewporter || !w.layer_shell || !w.shm) return false;
    g.buf = pixel();
    if (!g.buf) return false;
    g.surf = wl_compositor_create_surface(w.compositor);   // no user data: never a pointer/keyboard focus of ours
    wl_region *none = wl_compositor_create_region(w.compositor);
    wl_surface_set_input_region(g.surf, none);
    wl_region_destroy(none);
    g.vp = wp_viewporter_get_viewport(w.viewporter, g.surf);
    g.layer = zwlr_layer_shell_v1_get_layer_surface(w.layer_shell, g.surf, o->wl, ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM,
                                                    "delayos-desktop-band");
    zwlr_layer_surface_v1_add_listener(g.layer, &layer_l, nullptr);
    zwlr_layer_surface_v1_set_anchor(g.layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT);
    zwlr_layer_surface_v1_set_exclusive_zone(g.layer, -1);          // output coordinates, like the wallpaper
    zwlr_layer_surface_v1_set_keyboard_interactivity(g.layer, 0);
    zwlr_layer_surface_v1_set_size(g.layer, uint32_t(g.w), uint32_t(g.h));
    zwlr_layer_surface_v1_set_margin(g.layer, g.y, 0, 0, g.x);
    wl_surface_commit(g.surf);                                      // the first configure follows
    return true;
}
} // namespace

void show(Output *o, const Rect &r) {
    float x0 = r.x, y0 = r.y, x1 = r.x + r.w, y1 = r.y + r.h;
    if (o && o->lw > 0 && o->lh > 0) {
        x0 = std::clamp(x0, 0.f, float(o->lw)); x1 = std::clamp(x1, 0.f, float(o->lw));
        y0 = std::clamp(y0, 0.f, float(o->lh)); y1 = std::clamp(y1, 0.f, float(o->lh));
    }
    int x = int(std::floor(x0)), y = int(std::floor(y0));
    int w = std::max(1, int(std::lround(x1 - x0))), h = std::max(1, int(std::lround(y1 - y0)));
    if (g.surf && x == g.x && y == g.y && w == g.w && h == g.h) return;
    g.x = x; g.y = y; g.w = w; g.h = h;
    if (!g.surf) { if (!create(o)) g = State(); return; }
    g.dirty = true;
    // one geometry per frame; if no frame comes (the desktop is covered) at most 20 a second
    if (g.configured && (!g.frame || Loop::now_us() - g.sent_us > 50000)) apply();
}

void hide() {
    if (g.frame) wl_callback_destroy(g.frame);
    if (g.vp) wp_viewport_destroy(g.vp);
    if (g.layer) zwlr_layer_surface_v1_destroy(g.layer);
    if (g.surf) wl_surface_destroy(g.surf);
    if (g.buf) wl_buffer_destroy(g.buf);
    g = State();
}
}
