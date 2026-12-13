// 하는 일: 음량/밝기 OSD (OS-01..07). kded 의 음량 키(audioshortcutsservice), 밝기 키(PowerDevil), 미디어 키(mprisservice)가
//          부르는 org.kde.osdService (/org/kde/osdService, 이름 org.kde.plasmashell) 를 셸이 직접 받아요.
//          화면 위 가운데 450x65 표면, 입력은 통과(투명), 2.5 초 뒤 사라져요. 처음 보일 때만 표면을 만들어요.
// 부르는 곳: D-Bus (kded6, powerdevil, 앱). main 에서는 등록만 (start()).
#include "bus/bus.h"
#include "core/log.h"
#include "core/i18n.h"
#include "core/loop.h"
#include "session/kit.h"
#include "ui/surface.h"
#include "wl/wl.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>

namespace ds::s3::osd {
namespace {
constexpr int kW = 450, kH = 65;

class Osd : public Surface {
public:
    Osd() : Surface([] {
        LayerSpec s;
        s.layer = LayerSpec::Overlay;
        s.anchor = LayerSpec::AnchorTop;
        s.width = kW; s.height = kH;
        s.margin[0] = 6;
        s.keyboard = LayerSpec::KbNone;
        s.ns = "delayos-osd";
        return s;
    }()) {}

    std::string glyph_name, title_s;
    bool progress = false;
    int value = 0, max = 100;
    float fill_from = 0, fill_to = 0;     // fraction shown, animated (OS-06)
    Anim fill, in;
    int timer = -1;
    TextLayout title_, pct_;

    float fill_now() const {
        if (!fill.ms) return fill_to;
        float p = theme::ease_out(fill.t());
        return fill_from + (fill_to - fill_from) * p;
    }

    void showit(const std::string &g, const std::string &title, bool prog, int v, int mx) {
        bool fresh = !visible();
        float cur = fill_now();
        glyph_name = g; title_s = title; progress = prog; value = v; max = mx > 0 ? mx : 100;
        float target = std::max(0.f, std::min(1.f, float(v) / float(max)));
        const auto &t = theme::get();
        int sl = t.ms(theme::T::slideMs);
        if (fresh || sl <= 0) { fill_from = fill_to = target; fill = Anim(); }
        else {
            // first frame already 55 % of the way, the rest eases out in slideMs
            fill_from = cur + (target - cur) * .55f;
            fill_to = target;
            fill.start(sl);
        }
        if (fresh) in.start(t.ms(240));
        layout_text();
        if (fresh) show(); else invalidate();
        if (timer >= 0) Loop::get().cancel(timer);
        timer = Loop::get().after(2500, [this] {
            timer = -1;
            hide();
            const auto &t = theme::get();
            if (t.tier == "low" || t.tier == "potato") release_buffers();
        });
    }
    void layout_text() {
        float s = scale();
        char b[16];
        snprintf(b, sizeof b, "%d%%", value);
        pct_.set(b, 12, Weight::Normal, s);
        float right = progress ? kW - 16 - pct_.width() - 12 : kW - 12;
        title_.set(title_s, 14, Weight::SemiBold, s, right - 62);
    }
    void resized() override {
        layout_text();
        // OS-01: transparent for input
        wl_region *r = wl_compositor_create_region(Wl::get().compositor);
        wl_surface_set_input_region(wl(), r);
        wl_region_destroy(r);
    }
    bool animating() override { return in.running() || fill.running(); }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = theme::get();
        float sx = 1, a = 1;
        if (in.ms) { sx = .6f + .4f * ease_out_back(in.t(), .9f); a = theme::ease_out(std::min(1.f, in.t() * 240.f / 180.f)); }
        float bw = kW * sx, bx = (kW - bw) / 2;
        Color tint = t.dark ? Color::rgb(0x0E1224) : glass_dark();
        c.round(Rect{bx, 0, bw, float(kH)}, theme::T::rXl, tint.with_alpha(a));
        c.border(Rect{bx, 0, bw, float(kH)}, theme::T::rXl, 1, (t.dark ? Color::white(.14f) : Color::white(.50f)).with_alpha(a));
        float x0 = bx + theme::T::rXl * .8f, ew = bw - 2 * (x0 - bx);
        for (int i = 0; i < 24 && ew > 0; i++) {
            float u = (i + .5f) / 24;
            c.fill(Rect{x0 + ew * i / 24.f, 0, ew / 24.f + .25f, 1}, t.accent.with_alpha((t.dark ? .45f : .35f) * (1 - std::fabs(u * 2 - 1)) * a));
        }
        Rect tile{14, (kH - 36) / 2.f, 36, 36};
        c.round(tile, theme::T::rSm, button_bg().with_alpha(a));
        glyph(c, glyph_name, tile, 20, text1().with_alpha(a));
        float x = 62;
        float colh = title_.height() + (progress ? 6 + 4 : 0);
        float y = (kH - colh) / 2;
        c.text(title_, x, y + title_.ascent(), text1().with_alpha(a));
        if (progress) {
            float right = kW - 16 - pct_.width() - 12;
            Rect track{x, y + title_.height() + 6, right - x, 4};
            c.round(track, 2, (t.dark ? Color::white(.14f) : Color::black(.10f)).with_alpha(a));
            float f = fill_now();
            if (f > 0) c.round(Rect{track.x, track.y, std::max(4.f, track.w * f), 4}, 2,
                               (value > 100 ? Color::rgb(0xE6A817) : t.accent).with_alpha(a));
            c.text(pct_, kW - 16 - pct_.width(), baseline_mid(pct_, 0, kH), text2().with_alpha(a));
        }
    }
};

std::unique_ptr<Osd> g;
Osd &osd() { if (!g) g = std::make_unique<Osd>(); return *g; }

const char *vol_glyph(int v) { return v <= 0 ? "volume-x" : v < 34 ? "volume-low" : "volume"; }

void progress(const char *g_, const std::string &title, int v, int mx) { osd().showit(g_, title, true, v, mx); }
void text(const char *g_, const std::string &t) { osd().showit(g_, t, false, 0, 100); }

int on_call(sd_bus_message *m, void *, sd_bus_error *) {
    uint8_t mt = 0;
    if (sd_bus_message_get_type(m, &mt) < 0 || mt != SD_BUS_MESSAGE_METHOD_CALL) return 0;
    const char *ifc = sd_bus_message_get_interface(m);
    if (ifc && strcmp(ifc, "org.kde.osdService")) return 0;   // Introspect, Properties: not ours
    const char *mem = sd_bus_message_get_member(m);
    const char *sig = sd_bus_message_get_signature(m, 1);
    perf_mark_input();
    int32_t a = 0, b = 100;
    const char *s1 = nullptr, *s2 = nullptr;
    int bl = 0;
    if (!strcmp(mem, "volumeChanged")) {
        if (!strcmp(sig, "ii")) sd_bus_message_read(m, "ii", &a, &b); else sd_bus_message_read(m, "i", &a);
        progress(vol_glyph(a), _("Volume"), a, b);
    } else if (!strcmp(mem, "microphoneVolumeChanged")) {
        sd_bus_message_read(m, "i", &a);
        progress("mic", _("Microphone"), a, 100);
    } else if (!strcmp(mem, "brightnessChanged") || !strcmp(mem, "screenBrightnessChanged")) {
        sd_bus_message_read_basic(m, 'i', &a);
        std::string label = _("Brightness");
        if (!strcmp(mem, "screenBrightnessChanged")) {
            // (i percent, s display id, s display label, i priority, (iiii) geometry): label only with several screens
            const char *id = nullptr, *lab = nullptr;
            int32_t prio = 0;
            if (sd_bus_message_read(m, "ssi", &id, &lab, &prio) >= 0 && lab && *lab && prio > 0) label = lab;
        }
        progress("sun", label, a, 100);
    } else if (!strcmp(mem, "keyboardBrightnessChanged")) {
        sd_bus_message_read(m, "i", &a);
        progress("keyboard", _("Keyboard backlight"), a, 100);
    } else if (!strcmp(mem, "mediaPlayerVolumeChanged")) {
        sd_bus_message_read(m, "iss", &a, &s1, &s2);
        progress(vol_glyph(a), s1 && *s1 ? s1 : _("Volume"), a, 100);
    } else if (!strcmp(mem, "showText")) {
        sd_bus_message_read(m, "ss", &s1, &s2);
        text(s1 && strstr(s1, "volume") ? "volume" : "monitor", s2 ? s2 : "");
    } else if (!strcmp(mem, "kbdLayoutChanged")) {
        sd_bus_message_read(m, "s", &s1);
        text("keyboard", s1 ? s1 : "");
    } else if (!strcmp(mem, "virtualDesktopChanged")) {
        sd_bus_message_read(m, "s", &s1);
        text("monitor", s1 ? s1 : "");
    } else if (!strcmp(mem, "wifiEnabledChanged")) {
        sd_bus_message_read(m, "b", &bl);
        text(bl ? "wifi" : "wifi-off", bl ? _("Wi-Fi on") : _("Wi-Fi off"));
    } else if (!strcmp(mem, "bluetoothEnabledChanged")) {
        sd_bus_message_read(m, "b", &bl);
        text(bl ? "bluetooth" : "bluetooth-off", bl ? _("Bluetooth on") : _("Bluetooth off"));
    } else if (!strcmp(mem, "touchpadEnabledChanged")) {
        sd_bus_message_read(m, "b", &bl);
        text("grid", bl ? _("Touchpad on") : _("Touchpad off"));
    } else if (!strcmp(mem, "wwanEnabledChanged")) {
        sd_bus_message_read(m, "b", &bl);
        text("globe", bl ? _("Mobile data on") : _("Mobile data off"));
    } else if (!strcmp(mem, "virtualKeyboardEnabledChanged")) {
        sd_bus_message_read(m, "b", &bl);
        text("keyboard", bl ? _("On-screen keyboard on") : _("On-screen keyboard off"));
    } else if (!strcmp(mem, "powerManagementInhibitedChanged")) {
        sd_bus_message_read(m, "b", &bl);
        text("moon", bl ? _("Automatic sleep off") : _("Automatic sleep on"));
    } else if (!strcmp(mem, "powerProfileChanged")) {
        sd_bus_message_read(m, "s", &s1);
        std::string p = s1 ? s1 : "";
        text(p == "performance" ? "zap" : p == "power-saver" ? "leaf" : "activity",
             p == "performance" ? _("Best performance") : p == "power-saver" ? _("Power saver") : _("Balanced"));
    } else if (!strcmp(mem, "hide")) {
        if (g && g->visible()) g->hide();
    } else return 0;
    return sd_bus_reply_method_return(m, "");
}
}

void start() {
    sd_bus *b = bus::session();
    if (!b) return;
    // a plain object callback: osdService has two volumeChanged signatures (i and ii), which a vtable cannot hold
    sd_bus_add_object(b, nullptr, "/org/kde/osdService", on_call, nullptr);
    sd_bus_request_name_async(b, nullptr, "org.kde.plasmashell", SD_BUS_NAME_ALLOW_REPLACEMENT | SD_BUS_NAME_REPLACE_EXISTING, nullptr, nullptr);
}
}
