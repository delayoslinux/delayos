// 하는 일: wl.h 구현. Wayland 이벤트를 받아 포커스가 있는 Surface 로 넘겨요.
#include "wl/wl.h"
#include "core/log.h"
#include "core/loop.h"
#include "ui/surface.h"
#include <cstring>
#include <sys/epoll.h>
#include <sys/mman.h>
#include <unistd.h>
#include <linux/input-event-codes.h>
#include "wl/protocols.h"
#include "fractional-scale-v1-client-protocol.h"
#include "cursor-shape-v1-client-protocol.h"
#include "text-input-unstable-v3-client-protocol.h"
#include "plasma-window-management-client-protocol.h"
#include "blur-client-protocol.h"
#include "keyboard-shortcuts-inhibit-unstable-v1-client-protocol.h"

namespace ds {
// M17: zwp_keyboard_shortcuts_inhibit_manager_v1 (kept outside Wl: its layout is public ABI); Surface::set_shortcuts_inhibit
zwp_keyboard_shortcuts_inhibit_manager_v1 *g_shortcuts_inhibit = nullptr;

Wl &Wl::get() { static Wl *w = new Wl; return *w; }   // never destroyed (exit order, G2)

static Surface *from(wl_surface *s) {
    return s ? static_cast<Surface *>(wl_surface_get_user_data(s)) : nullptr;
}

struct WlListeners {
    // ---------------------------------------------------------------- outputs
    static void out_geometry(void *d, wl_output *, int32_t x, int32_t y, int32_t, int32_t, int32_t, const char *, const char *, int32_t t) {
        auto *o = static_cast<Output *>(d);
        o->x = x; o->y = y; o->transform = t;
    }
    static void out_mode(void *d, wl_output *, uint32_t flags, int32_t w, int32_t h, int32_t) {
        auto *o = static_cast<Output *>(d);
        if (flags & WL_OUTPUT_MODE_CURRENT) { o->width = w; o->height = h; }
    }
    static void out_done(void *d, wl_output *) {
        auto *o = static_cast<Output *>(d);
        if (!o->done) {
            o->done = true;
            for (auto &f : Wl::get().on_output_added) f(o);
        } else {
            // a later done: scale or resolution changed (the dock's side margins were left from the old width,
            // KWin closed it as invalid geometry and nothing was reserved any more: retest K4 at 200 %)
            for (auto &f : Wl::get().on_output_changed) f(o);
        }
    }
    static void out_scale(void *d, wl_output *, int32_t s) { static_cast<Output *>(d)->scale = s; }
    static void out_name(void *d, wl_output *, const char *n) { static_cast<Output *>(d)->name = n; }
    static void out_desc(void *d, wl_output *, const char *n) { static_cast<Output *>(d)->desc = n; }
    static constexpr wl_output_listener output_l = {out_geometry, out_mode, out_done, out_scale, out_name, out_desc};

    // xdg-output: logical geometry of each output (desktop icons, primary screen)
    static void xo_pos(void *d, zxdg_output_v1 *, int32_t x, int32_t y) { auto *o = static_cast<Output *>(d); o->lx = x; o->ly = y; }
    static void xo_size(void *d, zxdg_output_v1 *, int32_t w, int32_t h) { auto *o = static_cast<Output *>(d); o->lw = w; o->lh = h; }
    static void xo_done(void *, zxdg_output_v1 *) {}
    static void xo_name(void *, zxdg_output_v1 *, const char *) {}
    static void xo_desc(void *, zxdg_output_v1 *, const char *) {}
    static constexpr zxdg_output_v1_listener xdg_output_l = {xo_pos, xo_size, xo_done, xo_name, xo_desc};
    static void watch_xdg(Output *o) {
        Wl &w = Wl::get();
        if (!w.xdg_output || o->xdg) return;
        o->xdg = zxdg_output_manager_v1_get_xdg_output(w.xdg_output, o->wl);
        zxdg_output_v1_add_listener(o->xdg, &xdg_output_l, o);
    }

    // ---------------------------------------------------------------- pointer
    static void p_enter(void *, wl_pointer *p, uint32_t serial, wl_surface *s, wl_fixed_t x, wl_fixed_t y) {
        Wl &w = Wl::get();
        w.last_serial = serial; w.clipboard_retry();
        w.enter_serial_ = serial;
        if (w.cursor_shape) {
            if (!w.cursor_dev_) w.cursor_dev_ = wp_cursor_shape_manager_v1_get_pointer(w.cursor_shape, p);
            wp_cursor_shape_device_v1_set_shape(w.cursor_dev_, serial, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT);
            w.cursor_now_ = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT;
        }
        w.pointer_focus = from(s);
        w.px_ = wl_fixed_to_double(x); w.py_ = wl_fixed_to_double(y);
        if (w.pointer_focus) w.pointer_focus->pointer_enter(float(w.px_), float(w.py_));
    }
    static void p_leave(void *, wl_pointer *, uint32_t, wl_surface *) {
        Wl &w = Wl::get();
        if (w.pointer_focus) w.pointer_focus->pointer_leave();
        w.pointer_focus = nullptr;
    }
    static void p_motion(void *, wl_pointer *, uint32_t, wl_fixed_t x, wl_fixed_t y) {
        perf_mark_input();
        Wl &w = Wl::get();
        w.px_ = wl_fixed_to_double(x); w.py_ = wl_fixed_to_double(y);
        if (w.pointer_focus) w.pointer_focus->pointer_motion(float(w.px_), float(w.py_));
    }
    static void p_button(void *, wl_pointer *, uint32_t serial, uint32_t, uint32_t button, uint32_t state) {
        perf_mark_input();
        Wl &w = Wl::get();
        w.last_serial = serial; w.clipboard_retry();
        g_input_urgent = true;
        if (w.pointer_focus) w.pointer_focus->pointer_button(button, state == WL_POINTER_BUTTON_STATE_PRESSED, float(w.px_), float(w.py_));
        g_input_urgent = false;
    }
    static void p_axis(void *, wl_pointer *, uint32_t, uint32_t axis, wl_fixed_t v) {
        Wl &w = Wl::get();
        if (!w.pointer_focus) return;
        float d = float(wl_fixed_to_double(v));
        if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) w.pointer_focus->pointer_axis(0, d);
        else w.pointer_focus->pointer_axis(d, 0);
    }
    static void p_frame(void *, wl_pointer *) {}
    static void p_source(void *, wl_pointer *, uint32_t) {}
    static void p_stop(void *, wl_pointer *, uint32_t, uint32_t) {}
    static void p_discrete(void *, wl_pointer *, uint32_t, int32_t) {}
    static void p_v120(void *, wl_pointer *, uint32_t, int32_t) {}
    static void p_relative(void *, wl_pointer *, uint32_t, uint32_t) {}
    static constexpr wl_pointer_listener pointer_l = {p_enter, p_leave, p_motion, p_button, p_axis, p_frame,
                                                      p_source, p_stop, p_discrete, p_v120, p_relative};

    // ---------------------------------------------------------------- keyboard
    // The keymap arrives with the first events of the connection, before the window's first frame, and compiling
    // it takes 1.5 ms (7800X3D, 2026-12-25; a tenth of an app start). Nothing needs it until the first key or
    // modifier event, and those only come once the window is shown and has the keyboard: the text is kept mapped
    // and compiled there. (File statics, not members: Wl's layout is part of libdelayui's ABI.)
    // 자판 배열은 처음 키나 조합 키 소식이 올 때 컴파일해요. 창이 처음 그려지기 전에는 쓸 일이 없어요.
    static inline void *km_text_ = nullptr;
    static inline uint32_t km_size_ = 0;
    static void k_keymap(void *, wl_keyboard *, uint32_t format, int32_t fd, uint32_t size) {
        if (km_text_) { munmap(km_text_, km_size_); km_text_ = nullptr; }
        if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) { close(fd); return; }
        void *m = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
        close(fd);
        if (m == MAP_FAILED) return;
        km_text_ = m; km_size_ = size;
    }
    static void keymap_now(Wl &w) {
        if (!km_text_) return;
        void *m = km_text_; km_text_ = nullptr;
        if (!w.xkb_ctx_) w.xkb_ctx_ = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
        xkb_keymap *km = xkb_keymap_new_from_string(w.xkb_ctx_, static_cast<const char *>(m), XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
        munmap(m, km_size_);
        if (!km) return;
        if (w.xkb) xkb_state_unref(w.xkb);
        if (w.keymap_) xkb_keymap_unref(w.keymap_);
        w.keymap_ = km;
        w.xkb = xkb_state_new(km);
    }
    static void k_enter(void *, wl_keyboard *, uint32_t serial, wl_surface *s, wl_array *) {
        Wl &w = Wl::get();
        w.last_serial = serial; w.clipboard_retry();
        w.keyboard_focus = from(s);
        if (w.keyboard_focus) w.keyboard_focus->keyboard_enter();
    }
    static void k_leave(void *, wl_keyboard *, uint32_t, wl_surface *) {
        Wl &w = Wl::get();
        w.stop_repeat();
        Surface *f = w.keyboard_focus;
        w.keyboard_focus = nullptr;
        if (f) f->keyboard_leave();
    }
    static void k_key(void *, wl_keyboard *, uint32_t serial, uint32_t, uint32_t key, uint32_t state) {
        perf_mark_input();
        Wl &w = Wl::get();
        w.last_serial = serial; w.clipboard_retry();
        keymap_now(w);
        if (!w.xkb) return;
        KeyEvent e{};
        e.keycode = key + 8;
        e.sym = xkb_state_key_get_one_sym(w.xkb, e.keycode);
        xkb_state_key_get_utf8(w.xkb, e.keycode, e.utf8, sizeof e.utf8);
        e.pressed = state == WL_KEYBOARD_KEY_STATE_PRESSED;
        e.ctrl = xkb_state_mod_name_is_active(w.xkb, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0;
        e.shift = xkb_state_mod_name_is_active(w.xkb, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0;
        e.alt = xkb_state_mod_name_is_active(w.xkb, XKB_MOD_NAME_ALT, XKB_STATE_MODS_EFFECTIVE) > 0;
        e.super = xkb_state_mod_name_is_active(w.xkb, XKB_MOD_NAME_LOGO, XKB_STATE_MODS_EFFECTIVE) > 0;
        if (e.pressed && w.keymap_ && xkb_keymap_key_repeats(w.keymap_, e.keycode)) w.start_repeat(e);
        else if (!e.pressed && w.repeat_ev_.keycode == e.keycode) w.stop_repeat();
        g_input_urgent = true;
        if (w.keyboard_focus) w.keyboard_focus->key(e);
        g_input_urgent = false;
    }
    static void k_mods(void *, wl_keyboard *, uint32_t, uint32_t dep, uint32_t lat, uint32_t lock, uint32_t group) {
        Wl &w = Wl::get();
        keymap_now(w);
        if (w.xkb) xkb_state_update_mask(w.xkb, dep, lat, lock, 0, 0, group);
    }
    static void k_repeat(void *, wl_keyboard *, int32_t rate, int32_t delay) {
        Wl::get().repeat_rate = rate;
        Wl::get().repeat_delay = delay;
    }
    static constexpr wl_keyboard_listener keyboard_l = {k_keymap, k_enter, k_leave, k_key, k_mods, k_repeat};

    // ---------------------------------------------------------------- seat / registry
    static void seat_caps(void *, wl_seat *s, uint32_t caps) {
        Wl &w = Wl::get();
        if ((caps & WL_SEAT_CAPABILITY_POINTER) && !w.pointer_) {
            w.pointer_ = wl_seat_get_pointer(s);
            wl_pointer_add_listener(w.pointer_, &pointer_l, nullptr);
        } else if (!(caps & WL_SEAT_CAPABILITY_POINTER) && w.pointer_) {
            wl_pointer_release(w.pointer_);
            w.pointer_ = nullptr;
        }
        if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !w.keyboard_) {
            w.keyboard_ = wl_seat_get_keyboard(s);
            wl_keyboard_add_listener(w.keyboard_, &keyboard_l, nullptr);
        } else if (!(caps & WL_SEAT_CAPABILITY_KEYBOARD) && w.keyboard_) {
            wl_keyboard_release(w.keyboard_);
            w.keyboard_ = nullptr;
        }
    }
    static void seat_name(void *, wl_seat *, const char *) {}
    static constexpr wl_seat_listener seat_l = {seat_caps, seat_name};

    static void wm_ping(void *, xdg_wm_base *b, uint32_t serial) { xdg_wm_base_pong(b, serial); }
    static constexpr xdg_wm_base_listener wm_l = {wm_ping};

    static void global(void *, wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
        Wl &w = Wl::get();
        auto bind = [&](const wl_interface *i, uint32_t max) { return wl_registry_bind(r, name, i, ver < max ? ver : max); };
        if (!strcmp(iface, wl_compositor_interface.name)) {
            w.compositor_version = ver < 6 ? ver : 6;
            w.compositor = static_cast<wl_compositor *>(bind(&wl_compositor_interface, 6));
        } else if (!strcmp(iface, wl_shm_interface.name)) w.shm = static_cast<wl_shm *>(bind(&wl_shm_interface, 1));
        else if (!strcmp(iface, wl_seat_interface.name) && !w.seat) {
            w.seat = static_cast<wl_seat *>(bind(&wl_seat_interface, 8));
            wl_seat_add_listener(w.seat, &seat_l, nullptr);
        } else if (!strcmp(iface, wl_output_interface.name)) {
            auto *o = new Output;
            o->global = name;
            o->wl = static_cast<wl_output *>(bind(&wl_output_interface, 4));
            wl_output_add_listener(o->wl, &output_l, o);
            w.outputs.push_back(o);
            watch_xdg(o);
        } else if (!strcmp(iface, zwlr_layer_shell_v1_interface.name))
            w.layer_shell = static_cast<zwlr_layer_shell_v1 *>(bind(&zwlr_layer_shell_v1_interface, 4));
        else if (!strcmp(iface, xdg_wm_base_interface.name)) {
            w.wm_base = static_cast<xdg_wm_base *>(bind(&xdg_wm_base_interface, 5));
            xdg_wm_base_add_listener(w.wm_base, &wm_l, nullptr);
        } else if (!strcmp(iface, wp_viewporter_interface.name))
            w.viewporter = static_cast<wp_viewporter *>(bind(&wp_viewporter_interface, 1));
        else if (!strcmp(iface, wp_fractional_scale_manager_v1_interface.name))
            w.fractional = static_cast<wp_fractional_scale_manager_v1 *>(bind(&wp_fractional_scale_manager_v1_interface, 1));
        else if (!strcmp(iface, wp_cursor_shape_manager_v1_interface.name))
            w.cursor_shape = static_cast<wp_cursor_shape_manager_v1 *>(bind(&wp_cursor_shape_manager_v1_interface, 1));
        else if (!strcmp(iface, zwp_text_input_manager_v3_interface.name))
            w.text_input_mgr = static_cast<zwp_text_input_manager_v3 *>(bind(&zwp_text_input_manager_v3_interface, 1));
        else if (!strcmp(iface, org_kde_plasma_window_management_interface.name)) {
            w.windows = static_cast<org_kde_plasma_window_management *>(bind(&org_kde_plasma_window_management_interface, 16));
            if (w.windows_bound) w.windows_bound();
        }
        else if (!strcmp(iface, org_kde_kwin_blur_manager_interface.name))
            w.blur = static_cast<org_kde_kwin_blur_manager *>(bind(&org_kde_kwin_blur_manager_interface, 1));
        else if (!strcmp(iface, org_kde_kwin_shadow_manager_interface.name))
            w.shadow = static_cast<org_kde_kwin_shadow_manager *>(bind(&org_kde_kwin_shadow_manager_interface, 2));
        else if (!strcmp(iface, xdg_activation_v1_interface.name))
            w.activation = static_cast<xdg_activation_v1 *>(bind(&xdg_activation_v1_interface, 1));
        else if (!strcmp(iface, zxdg_output_manager_v1_interface.name)) {
            w.xdg_output = static_cast<zxdg_output_manager_v1 *>(bind(&zxdg_output_manager_v1_interface, 3));
            for (auto *o : w.outputs) watch_xdg(o);
        } else if (!strcmp(iface, ext_data_control_manager_v1_interface.name))
            w.data_control = static_cast<ext_data_control_manager_v1 *>(bind(&ext_data_control_manager_v1_interface, 1));
        else if (!strcmp(iface, zwlr_data_control_manager_v1_interface.name))
            w.data_control_wlr = static_cast<zwlr_data_control_manager_v1 *>(bind(&zwlr_data_control_manager_v1_interface, 2));
        else if (!strcmp(iface, zxdg_decoration_manager_v1_interface.name))
            w.decoration = static_cast<zxdg_decoration_manager_v1 *>(bind(&zxdg_decoration_manager_v1_interface, 1));
        else if (!strcmp(iface, wl_data_device_manager_interface.name))
            w.data_mgr = static_cast<wl_data_device_manager *>(bind(&wl_data_device_manager_interface, 3));
        else if (!strcmp(iface, zwp_keyboard_shortcuts_inhibit_manager_v1_interface.name))
            g_shortcuts_inhibit = static_cast<zwp_keyboard_shortcuts_inhibit_manager_v1 *>(bind(&zwp_keyboard_shortcuts_inhibit_manager_v1_interface, 1));
    }
    static void global_remove(void *, wl_registry *, uint32_t name) {
        Wl &w = Wl::get();
        for (size_t i = 0; i < w.outputs.size(); i++)
            if (w.outputs[i]->global == name) {
                Output *o = w.outputs[i];
                w.outputs.erase(w.outputs.begin() + long(i));
                for (auto &f : w.on_output_removed) f(o);
                if (o->xdg) zxdg_output_v1_destroy(o->xdg);
                wl_output_release(o->wl);
                delete o;
                return;
            }
    }
    static constexpr wl_registry_listener registry_l = {global, global_remove};
};

bool Wl::connect() {
    display = wl_display_connect(nullptr);
    if (!display) { LOGE("cannot connect to the Wayland display"); return false; }
    wl_registry_add_listener(wl_display_get_registry(display), &WlListeners::registry_l, nullptr);
    wl_display_roundtrip(display);
    if (!compositor || !shm || (need_layer_shell ? !layer_shell : !wm_base)) {
        LOGE("the compositor lacks wl_compositor, wl_shm or %s", need_layer_shell ? "wlr-layer-shell" : "xdg-shell");
        return false;
    }
    wl_display_roundtrip(display);   // output names/modes, seat capabilities
    if (!need_layer_shell) data_init();   // apps: clipboard + drag and drop (the shell uses data-control in search/)
    Loop &l = Loop::get();
    l.watch(wl_display_get_fd(display), EPOLLIN, [this](uint32_t ev) {
        if (ev & (EPOLLERR | EPOLLHUP)) { LOGE("Wayland connection lost"); Loop::get().quit(1); return; }
        if (wl_display_dispatch(display) < 0) { LOGE("Wayland dispatch failed"); Loop::get().quit(1); }
    });
    l.before_sleep([this] {
        wl_display_dispatch_pending(display);
        wl_display_flush(display);
    });
    return true;
}

void Wl::start_repeat(const KeyEvent &e) {
    stop_repeat();
    if (repeat_rate <= 0) return;
    repeat_ev_ = e;
    repeat_ev_.repeat = true;
    // one-shot timers chained while the key is held; none at all once it is released
    repeat_timer_ = Loop::get().after(repeat_delay, [this] { repeat_tick(); });
}

void Wl::repeat_tick() {
    repeat_timer_ = -1;
    g_input_urgent = true;
    if (keyboard_focus) keyboard_focus->key(repeat_ev_);
    g_input_urgent = false;
    if (repeat_ev_.keycode) repeat_timer_ = Loop::get().after(1000 / repeat_rate, [this] { repeat_tick(); });
}

void Wl::stop_repeat() {
    if (repeat_timer_ >= 0) Loop::get().cancel(repeat_timer_);
    repeat_timer_ = -1;
    repeat_ev_.keycode = 0;
}

} // namespace ds

namespace ds {
void Wl::set_cursor(uint32_t shape) {
    if (!cursor_dev_ || shape == cursor_now_ || !pointer_focus) return;
    cursor_now_ = shape;
    wp_cursor_shape_device_v1_set_shape(cursor_dev_, enter_serial_, shape);
}
} // namespace ds

// AL-01: xdg-activation token for a launch (KWin gives the new window the focus only with one)
namespace ds {
namespace {
struct TokReq { std::function<void(const std::string &)> done; xdg_activation_token_v1 *t; int timeout = -1; };
void tok_done(void *d, xdg_activation_token_v1 *t, const char *token) {
    auto *r = static_cast<TokReq *>(d);
    if (r->timeout > 0) Loop::get().cancel(r->timeout);
    auto f = std::move(r->done);
    xdg_activation_token_v1_destroy(t);
    delete r;
    if (f) f(token ? token : "");
}
const xdg_activation_token_v1_listener tok_l = {tok_done};
}
void Wl::activation_token(std::function<void(const std::string &)> done) {
    if (!activation) { done(""); return; }
    auto *r = new TokReq{std::move(done), xdg_activation_v1_get_activation_token(activation)};
    if (!r->t) { auto f = std::move(r->done); delete r; f(""); return; }
    // A compositor missing the reply must not leave the launch pending indefinitely.
    r->timeout = Loop::get().after(500, [r] { tok_done(r, r->t, ""); });
    if (r->timeout < 0) { tok_done(r, r->t, ""); return; }
    xdg_activation_token_v1_add_listener(r->t, &tok_l, r);
    if (seat && last_serial) xdg_activation_token_v1_set_serial(r->t, last_serial, seat);
    Surface *s = keyboard_focus ? keyboard_focus : pointer_focus;
    if (s && s->wl()) xdg_activation_token_v1_set_surface(r->t, s->wl());
    xdg_activation_token_v1_commit(r->t);
    wl_display_flush(display);
}
} // namespace ds
