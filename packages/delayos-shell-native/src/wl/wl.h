// 하는 일: Wayland 연결. 전역 객체(compositor, shm, layer-shell, 분수 배율, 커서 모양, 입력기 text-input-v3,
//          KWin 창 목록/블러)를 묶고, 모니터(출력)와 좌석(마우스, 키보드)을 관리해요.
// 부르는 곳: ui/surface.cpp, core/main.cpp, 창 목록이 필요한 모듈(bar), 입력기(search).
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

struct zwlr_layer_shell_v1;
struct wp_viewporter;
struct wp_fractional_scale_manager_v1;
struct wp_cursor_shape_manager_v1;
struct wp_cursor_shape_device_v1;
struct zwp_text_input_manager_v3;
struct zwp_text_input_v3;
struct org_kde_plasma_window_management;
struct org_kde_kwin_blur_manager;
struct org_kde_kwin_shadow_manager;
struct xdg_activation_v1;
struct xdg_wm_base;
struct zxdg_output_manager_v1;
struct zxdg_output_v1;
struct ext_data_control_manager_v1;
struct zwlr_data_control_manager_v1;
struct zxdg_decoration_manager_v1;

namespace ds {

class Surface;

struct Output {
    wl_output *wl = nullptr;
    uint32_t global = 0;
    std::string name;          // "DP-1", "Virtual-1"
    std::string desc;
    int scale = 1;             // integer output scale (fallback when fractional scale is missing)
    int width = 0, height = 0; // current mode, device pixels
    int transform = 0;
    int x = 0, y = 0;          // wl_output.geometry position (compositor space; fallback for picking the primary)
    int lx = 0, ly = 0, lw = 0, lh = 0;   // xdg-output logical position and size (0 until known)
    zxdg_output_v1 *xdg = nullptr;
    bool done = false;
};

struct KeyEvent {
    xkb_keysym_t sym;
    uint32_t keycode;          // evdev + 8
    char utf8[16];             // text the key produces ("" for control keys)
    bool pressed, repeat;
    bool ctrl, shift, alt, super;
};

class Wl {
public:
    static Wl &get();
    bool connect();
    wl_display *display = nullptr;
    wl_compositor *compositor = nullptr;
    wl_shm *shm = nullptr;
    wl_seat *seat = nullptr;
    zwlr_layer_shell_v1 *layer_shell = nullptr;
    xdg_wm_base *wm_base = nullptr;
    wp_viewporter *viewporter = nullptr;
    wp_fractional_scale_manager_v1 *fractional = nullptr;
    wp_cursor_shape_manager_v1 *cursor_shape = nullptr;
    zwp_text_input_manager_v3 *text_input_mgr = nullptr;   // S2: search fields
    org_kde_plasma_window_management *windows = nullptr;   // S1: task list in the bar
    void (*windows_bound)() = nullptr;   // tasks: its dispatcher goes on at bind (KWin sends the open windows in the next roundtrip)
    org_kde_kwin_blur_manager *blur = nullptr;
    org_kde_kwin_shadow_manager *shadow = nullptr;        // PW-02 popup shadows
    xdg_activation_v1 *activation = nullptr;              // AL-01 launch tokens
    // AL-01: an xdg-activation token for a launch from the last input (empty without the protocol); `done` runs
    // once, from the event loop
    void activation_token(std::function<void(const std::string &)> done);
    zxdg_output_manager_v1 *xdg_output = nullptr;          // Output::lx/ly/lw/lh (S4 desktop)
    // clipboard without Klipper (S2): ext-data-control-v1 when the compositor has it, else the wlr one
    ext_data_control_manager_v1 *data_control = nullptr;
    zwlr_data_control_manager_v1 *data_control_wlr = nullptr;
    // libdelayui apps: xdg-shell windows with the KWin (server-side) decoration, clipboard and drag and drop
    bool need_layer_shell = true;                          // false in apps: only the shell needs wlr-layer-shell
    zxdg_decoration_manager_v1 *decoration = nullptr;
    wl_data_device_manager *data_mgr = nullptr;
    wl_data_device *data_dev = nullptr;
    // clipboard (text): set_clipboard owns the selection until another client takes it; paste reads the current
    // selection asynchronously (cb gets "" when there is none or it is not text)
    void set_clipboard(const std::string &text);
    void paste(std::function<void(const std::string &)> cb);
    bool can_paste() const;
    // any data (image/png, text/uri-list ...): items = (mime type, data); text items also answer the plain-text mimes.
    // Called before the first input serial (a fresh window), the selection is set at the first one by itself.
    void set_clipboard_items(std::vector<std::pair<std::string, std::string>> items);
    std::vector<std::string> clipboard_mimes() const;      // what the current selection offers
    // the first of `mimes` the selection offers: cb(mime, data); ("", "") when none
    void paste_mime(std::vector<std::string> mimes, std::function<void(const std::string &, const std::string &)> cb);
    bool owns_clipboard() const;                           // this app holds the selection
    std::function<void()> on_clipboard_lost;               // another client took it (after set_clipboard*)
    void clipboard_retry();                                // internal: a new input serial arrived
    // drag and drop from `origin` (call from a pointer press/motion handler): items = (mime type, data) pairs;
    // done(true) when a client took it
    void start_drag(Surface *origin, std::vector<std::pair<std::string, std::string>> items, std::function<void(bool)> done = {});
    void data_init();                                      // internal (wl/data.cpp)
    uint32_t compositor_version = 0;

    std::vector<Output *> outputs;
    // monitors: called after an output is announced (and its first `done`) or removed
    std::vector<std::function<void(Output *)>> on_output_added, on_output_removed;

    // focus and input state
    Surface *pointer_focus = nullptr, *keyboard_focus = nullptr;
    uint32_t last_serial = 0;            // latest input serial (for activation tokens, popups)
    // pointer shape over the focused surface: a wp_cursor_shape_device_v1_shape value (include
    // "cursor-shape-v1-client-protocol.h"; e.g. WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER for a hand). Reset to DEFAULT
    // on every pointer enter; a no-op when unchanged or without the protocol (S2: ST-29)
    void set_cursor(uint32_t shape);
    xkb_state *xkb = nullptr;
    int repeat_rate = 25, repeat_delay = 600;

private:
    friend struct WlListeners;
    wl_pointer *pointer_ = nullptr;
    wl_keyboard *keyboard_ = nullptr;
    wp_cursor_shape_device_v1 *cursor_dev_ = nullptr;
    uint32_t enter_serial_ = 0, cursor_now_ = 1;
    xkb_context *xkb_ctx_ = nullptr;
    xkb_keymap *keymap_ = nullptr;
    int repeat_timer_ = -1;
    KeyEvent repeat_ev_{};
    double px_ = 0, py_ = 0;
    void start_repeat(const KeyEvent &e);
    void stop_repeat();
    void repeat_tick();

public:
    // a known output's mode/scale/logical size changed (its next wl_output.done). Last member: apps built against
    // an older libdelayui keep the offsets of everything above.
    std::vector<std::function<void(Output *)>> on_output_changed;
};

} // namespace ds
