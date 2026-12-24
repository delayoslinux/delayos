// 하는 일: 화면에 붙는 모든 셸 표면(바, 팝업)의 바탕 클래스예요. layer-shell 표면 하나와
//          공유 메모리 버퍼 2개, 손상 영역, 분수 배율, 프레임 콜백, 애니메이션 진행을 맡아요.
//          바뀐 곳(invalidate)만 다시 그리고, 바뀐 게 없으면 아무 일도 하지 않아요.
// 부르는 곳: bar/bar.cpp, ui/popup.cpp, 모든 팝업 모듈(Popup 을 상속).
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include <pixman.h>
#include "gfx/canvas.h"
#include "wl/wl.h"

struct zwlr_layer_surface_v1;
struct wp_viewport;
struct wp_fractional_scale_v1;
struct org_kde_kwin_blur;
struct org_kde_kwin_shadow;
struct xdg_surface;
struct xdg_toplevel;
struct zxdg_toplevel_decoration_v1;
struct wl_data_offer;

namespace ds {

struct LayerSpec {
    enum Layer { Background = 0, Bottom = 1, Top = 2, Overlay = 3 };
    enum Anchor { AnchorTop = 1, AnchorBottom = 2, AnchorLeft = 4, AnchorRight = 8 };
    enum Keyboard { KbNone = 0, KbExclusive = 1, KbOnDemand = 2 };
    Layer layer = Top;
    uint32_t anchor = 0;
    int width = 0, height = 0;         // logical; 0 along an anchored pair = stretch
    int exclusive = 0;                 // exclusive zone (bar height), -1 = ignore others
    int margin[4] = {0, 0, 0, 0};      // top right bottom left
    Keyboard keyboard = KbNone;
    const char *ns = "delayos";        // layer namespace (KWin rules, screenshots)
    Output *output = nullptr;          // nullptr = the compositor picks (active screen)
    bool blur = false;                 // ask KWin to blur behind the translucent parts
    // drawn once and rarely changed (wallpaper): after the compositor releases the committed buffer both
    // shm buffers are freed (it keeps its own copy); the next invalidate allocates again
    bool static_content = false;
    bool shadow = false;               // PW-02: KWin draws a soft shadow around it (popups, menus, tooltips; not in lite)
    // libdelayui: an xdg-shell toplevel window (KWin draws the DelayOS title bar) instead of a layer surface.
    // layer/anchor/margin/exclusive/keyboard are ignored; width/height are the first size (the user may resize it)
    bool toplevel = false;
    std::string title, app_id;
    int min_w = 0, min_h = 0;
};

class Surface {
public:
    explicit Surface(const LayerSpec &s) : spec_(s) {}
    virtual ~Surface();
    Surface(const Surface &) = delete;
    Surface &operator=(const Surface &) = delete;

    void show();                       // create (first time) or map again; reuses buffers
    void hide();                       // unmap; keeps caches for a fast reopen (shm buffers go after DELAYUI_IDLE_FREE_MS)
    bool visible() const { return mapped_; }
    void release_buffers();            // free the shm buffers (low-RAM tiers, long hidden; static_content: any time)
    void set_size(int w, int h);       // logical
    void set_margin(int top, int right, int bottom, int left);
    void set_exclusive(int zone);
    void set_layer_geometry(uint32_t anchor, int w, int h, int top, int right, int bottom, int left);
    void set_anchor(uint32_t anchor);  // LayerSpec::Anchor* bits
    // take the keyboard focus back (CM-06: a closed submenu hands it to its parent): exclusive for one commit, then
    // the spec's own mode again
    void grab_keyboard();
    void set_keyboard(LayerSpec::Keyboard k);   // layer surfaces: change who gets the keys (an overlay that starts editing)
    void invalidate();                 // whole surface
    void invalidate(const Rect &r);    // logical rectangle
    int width() const { return w_; }
    int height() const { return h_; }
    float scale() const { return scale_; }
    Output *output() const { return spec_.output; }
    // the output the compositor actually shows this surface on (wl_surface.enter), else output(), else the first
    // one; a change calls output_changed() (S2: Start/Win+X/command bar land on the active screen, not outs[0])
    Output *shown_on() const;
    void on_enter(wl_output *o);
    wl_surface *wl() const { return surf_; }
    // logical rectangle on shown_on() from anchor, margins and size (other surfaces' exclusive zones not counted)
    Rect placed() const;

    // PW-04..06: open/close motion drawn from an offscreen copy of the content (scale, y shift, opacity), so
    // paint() runs only when the content changes. Pop: opacity 0→1, scale 0.96→1, y +8→0 in popMs, or from
    // 0.9 about (ox, oy) with no y shift (PW-05); close: opacity →0, scale →0.97 in closeMs. Slide: opacity +
    // y 40→0 in 180 ms. Fade: opacity 150 ms. Island (NT-06): width 0.6→1 OutBack 280 ms + opacity 220 ms,
    // out width →0.6 + opacity in 200 ms. Durations ×theme motion; motion 0 = instant. `done` runs after the
    // last frame (not when hide() or a new animate() cuts it short).
    enum class Motion { None, Pop, Slide, Fade, Island };
    void animate(Motion kind, bool closing, float ox = -1, float oy = -1, std::function<void()> done = {});
    bool anim_running() const { return anim_.kind != Motion::None; }

    // --- for subclasses
    virtual void paint(Canvas &c, const Rect &dirty) = 0;   // draw everything that meets `dirty`
    virtual void resized() {}                                // after a configure changed w/h/scale
    virtual void output_changed() { if (mapped_) { resized(); invalidate(); } }   // shown_on() changed
    virtual bool animating() { return false; }               // keep frame callbacks coming
    virtual void pointer_enter(float, float) {}
    virtual void pointer_motion(float, float) {}
    virtual void pointer_leave() {}
    virtual void pointer_button(uint32_t /*button*/, bool /*pressed*/, float, float) {}
    virtual void pointer_axis(float /*dx*/, float /*dy*/) {}
    virtual void key(const KeyEvent &) {}
    virtual void keyboard_enter() {}
    virtual void keyboard_leave() {}
    virtual void closed() {}                                 // the compositor closed the layer surface
    virtual void map_changed() {}                          // after visible() turned true (first frame) or false
    // toplevel windows (spec.toplevel)
    virtual void close_requested() { hide(); }               // the title bar close button / Alt+F4
    virtual void state_changed() {}                          // activated() / maximized() / fullscreen() changed
    void set_title(const std::string &t);
    void set_min_size(int w, int h);
    // largest size (0 = no limit). Equal to the min size: a fixed-size dialog, KWin shows no maximise button
    void set_max_size(int w, int h);
    // content zoom (Window::set_zoom): logical content units are this many surface units; invalidate(Rect) scales
    void set_content_zoom(float z);
    float content_zoom() const;
    void set_maximized(bool on);
    // M17: ask the compositor to pass its own shortcuts (Alt+F4, Meta, …) to this surface while it has the keyboard
    void set_shortcuts_inhibit(bool on);
    // start-up work that can wait until the first frame of the process is on screen (a scan, a big file): runs
    // then, or after 300 ms at the latest (no frame callback while the screen is off); right away once it was shown
    static void after_first_frame(std::function<void()> f);
    void set_fullscreen(bool on);
    void minimize();
    void set_parent(Surface *p);                             // dialogs: stay above `p`
    bool activated() const { return activated_; }
    bool maximized() const { return maximized_; }
    bool fullscreen() const { return fullscreen_; }
    // drag and drop onto this surface (apps): return true to accept; drop() gets the data of the first mime
    // type drop_enter accepted (text/uri-list for files)
    virtual bool drop_enter(float, float, const std::vector<std::string> &/*mimes*/) { return false; }
    virtual bool drop_motion(float, float) { return true; }
    virtual void drop_leave() {}
    virtual void drop(const std::string &/*mime*/, const std::string &/*data*/, float, float) {}
    std::string drop_mime;                                   // the type drop_enter chose (set it there; default: the first)
    // internal (xdg-shell listeners)
    void on_top_configure(int w, int h, bool activated, bool maximized, bool fullscreen);
    void on_xdg_configure(uint32_t serial);

    // internal (called by the Wayland listeners)
    void on_configure(uint32_t serial, uint32_t w, uint32_t h);
    void on_scale(float s);
    void on_frame(wl_callback *cb);
    void on_release(wl_buffer *b);
    void render();

protected:
    LayerSpec spec_;
    int w_ = 0, h_ = 0;                 // logical size
    float scale_ = 1.f;

private:
    struct Buf {
        wl_buffer *wl = nullptr;
        void *data = nullptr;
        size_t size = 0;
        pixman_image_t *img = nullptr;
        bool busy = false;
        pixman_region32_t stale;        // area this buffer still has to catch up on
        int bw = 0, bh = 0;
    };
    wl_surface *surf_ = nullptr;
    zwlr_layer_surface_v1 *layer_ = nullptr;
    wp_viewport *viewport_ = nullptr;
    wp_fractional_scale_v1 *frac_ = nullptr;
    org_kde_kwin_blur *blur_ = nullptr;
    org_kde_kwin_shadow *shadow_ = nullptr;
    xdg_surface *xsurf_ = nullptr;
    xdg_toplevel *top_ = nullptr;
    zxdg_toplevel_decoration_v1 *deco_ = nullptr;
    Surface *parent_ = nullptr;
    int pend_w_ = 0, pend_h_ = 0;
    bool activated_ = false, maximized_ = false, fullscreen_ = false;
    bool pend_act_ = false, pend_max_ = false, pend_full_ = false;
    void make_toplevel();
    void drop_toplevel();
    Buf buf_[2];
    pixman_region32_t damage_;          // device pixels, since the last commit
    bool configured_ = false, mapped_ = false, want_map_ = false;
    bool frame_pending_ = false, render_queued_ = false;
    wl_callback *frame_cb_ = nullptr;   // the newest frame request; older ones (an input commit came between) are ignored
    wl_output *entered_ = nullptr;      // last wl_surface.enter
    int bw_ = 0, bh_ = 0;               // buffer size in device pixels
    struct AnimState {
        Motion kind = Motion::None;
        bool closing = false;
        uint64_t t0 = 0;                // µs; 0 = starts with the next drawn frame
        float ox = -1, oy = -1;         // logical, surface-relative; < 0 = centre
        std::function<void()> done;
    } anim_;
    pixman_image_t *snap_ = nullptr;    // the content while animating (device pixels)
    pixman_region32_t snap_dirty_;
    void render_anim();
    void end_anim(bool run_done);
    void create();
    void make_layer();
    void make_shadow();
    void drop_shadow();
    void queue_render();
    Buf *take_buffer();
    void alloc(Buf &b);
    void free_buf(Buf &b);
    void idle_arm();                    // 0.3.0-6 (state in surface.cpp, no new members)
    void idle_fire();
    bool idle_now() const;
};
// M4: the compositor last configured the window as tiled (snapped to an edge or a quarter)
bool surface_tiled(const Surface *s);

} // namespace ds
