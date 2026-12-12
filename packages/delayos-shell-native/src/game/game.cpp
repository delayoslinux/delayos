// 하는 일: 게임 모드 표시(바 오른쪽 상태 영역, 순서 400). 게임 모드가 켜져 있을 때만 게임패드 아이콘이
//          보이고(꺼져 있으면 폭 0), 누르면 제어 센터(게임 모드 스위치가 있는 곳), 오른쪽 클릭은 전원 설정이에요.
//          켜짐/꺼짐은 delay-gamemode 가 만드는 $XDG_RUNTIME_DIR/delay-gaming 파일로 알아요 (파일 감시, 폴링 없음).
// 부르는 곳: bar (StatusReg 400, 모니터마다 하나).
#include "bar/bar.h"
#include "core/launch.h"
#include "settings/fswatch.h"
#include "ui/popup.h"
#include "ui/theme.h"
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <linux/input-event-codes.h>
#include <string>
#include <sys/stat.h>
#include <unordered_map>
#include <vector>
#include <nanosvg/nanosvg.h>
#include <nanosvg/nanosvgrast.h>

namespace ds {
namespace {
// icons.js "gamepad" (the Control Center's game mode glyph), Lucide 24 grid
constexpr const char *kPad =
    "M6 11h4 M8 9v4 M15 12h.01 M18 10h.01 M17.32 5H6.68a4 4 0 0 0-3.98 3.59C2.6 9.42 2 14.46 2 16a3 3 0 0 0 3 "
    "3c1 0 1.5-.5 2-1l1.41-1.41A2 2 0 0 1 9.83 16h4.34a2 2 0 0 1 1.41.59L17 18c.5.5 1 1 2 1a3 3 0 0 0 3-3c0-1.55-.6-6.58"
    "-.69-7.26A4 4 0 0 0 17.32 5Z";
constexpr float kGlyph = 16, kWidth = 34;

class GameItem;
std::vector<GameItem *> g_items;
bool g_on = false;
int g_watch = -1;

std::string state_file() {
    const char *r = getenv("XDG_RUNTIME_DIR");
    return std::string(r && *r ? r : "/tmp") + "/delay-gaming";
}

// a8 mask of the pad at px device pixels; one per size, kept (a few hundred bytes)
pixman_image_t *pad_mask(int px) {
    static std::unordered_map<int, pixman_image_t *> cache;
    auto it = cache.find(px);
    if (it != cache.end()) return it->second;
    std::string svg = std::string("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'><path d='") + kPad +
                      "' fill='none' stroke='#fff' stroke-width='1.5' stroke-linecap='round' stroke-linejoin='round'/></svg>";
    pixman_image_t *m = nullptr;
    if (NSVGimage *im = nsvgParse(svg.data(), "px", 96)) {
        std::vector<unsigned char> rgba(size_t(px) * size_t(px) * 4);
        NSVGrasterizer *ras = nsvgCreateRasterizer();
        nsvgRasterize(ras, im, 0, 0, float(px) / 24.f, rgba.data(), px, px, px * 4);
        nsvgDeleteRasterizer(ras);
        nsvgDelete(im);
        m = pixman_image_create_bits(PIXMAN_a8, px, px, nullptr, 0);
        auto *dst = reinterpret_cast<uint8_t *>(pixman_image_get_data(m));
        int stride = pixman_image_get_stride(m);
        for (int y = 0; y < px; y++)
            for (int x = 0; x < px; x++) dst[y * stride + x] = rgba[(size_t(y) * size_t(px) + size_t(x)) * 4 + 3];
    }
    cache[px] = m;
    return m;
}

void refresh();

class GameItem : public StatusItem {
public:
    GameItem() {
        if (g_items.empty()) {
            struct stat st;
            g_on = stat(state_file().c_str(), &st) == 0;
            std::string f = state_file();
            size_t s = f.find_last_of('/');
            g_watch = fswatch::add(f.substr(0, s), f.substr(s + 1), refresh, 20);
        }
        g_items.push_back(this);
    }
    ~GameItem() override {
        std::erase(g_items, this);
        if (g_items.empty() && g_watch >= 0) { fswatch::remove(g_watch); g_watch = -1; }
    }
    float width(float) override { return g_on ? kWidth : 0; }
    void paint(Canvas &c, const Rect &r, bool hover, bool pressed) override {
        if (!g_on || r.w <= 0) return;
        const auto &t = theme::get();
        if (pressed) c.round(r, 10, t.pressed());
        else if (hover) c.round(r, 10, t.hover());
        int px = int(std::lround(kGlyph * c.scale()));
        if (pixman_image_t *m = pad_mask(px))
            c.mask(m, c.px(r.x + (r.w - kGlyph) / 2), c.px(r.y + (r.h - kGlyph) / 2), t.accent);
    }
    void click(uint32_t button) override {
        if (button == BTN_RIGHT) launch::run({"setsid", "-f", "delay-settings", "power"});
        else popups::toggle("controlcenter");
    }
    const char *popup() override { return "controlcenter"; }
};

void refresh() {
    struct stat st;
    bool on = stat(state_file().c_str(), &st) == 0;
    if (on == g_on) return;
    g_on = on;
    for (auto *i : g_items) if (i->relayout) i->relayout(); else if (i->invalidate) i->invalidate();
}

bar::StatusReg reg(400, [] { return static_cast<StatusItem *>(new GameItem); });
} // namespace
} // namespace ds
