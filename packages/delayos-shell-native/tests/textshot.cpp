// 하는 일: 렌더 시험. 여러 문자(한글, 한자/가나, 키릴, 히브리어/아랍어 RTL, 데바나가리, 타이, 이모지)와
//          선 아이콘을 PNG 로 그려요. Wayland 없이 돌아서 VM/빌드 VM 어디서나 확인할 수 있어요.
//   delay-shell-native-textshot out.png [scale]
#include "core/i18n.h"
#include "gfx/canvas.h"
#include "gfx/glyphs.h"
#include "gfx/text.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <png.h>
#include <vector>

using namespace ds;

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s out.png [scale]\n", argv[0]); return 2; }
    float s = argc > 2 ? float(atof(argv[2])) : 1.f;
    i18n::init();
    int W = int(560 * s), H = int(360 * s);
    pixman_image_t *img = pixman_image_create_bits(PIXMAN_a8r8g8b8, W, H, nullptr, 0);
    Canvas c(img, s);
    c.fill_src(Rect{0, 0, 560, 360}, Color::rgb(0x1C1C1F));
    const char *lines[] = {"DelayOS 시작 설정 Settings", "日本語 スクリーンショット 中文设置", "Русский Терминал",
                           "עברית שלום world", "العربية مرحبا 123", "हिन्दी नमस्ते", "ภาษาไทย สวัสดี", "😀 👍 ☺ emoji 🇰🇷",
                           "Elided: a very long application name that does not fit"};
    auto t0 = std::chrono::steady_clock::now();
    float y = 24;
    for (auto l : lines) {
        TextLayout t;
        t.set(l, 14, Weight::Normal, s, 300);
        c.round(Rect{12, y - 16, 312, 24}, 6, Color::white(.06f));
        c.text(t, 16, y, Color::rgb(0xFFFFFF));
        y += 32;
    }
    const char *g[] = {"search", "taskview", "wifi", "volume", "battery", "bell", "gamepad", "sun"};
    for (int i = 0; i < 8; i++)
        if (pixman_image_t *m = glyph::mask(g[i], int(18 * s), 1.5f)) c.mask(m, c.px(360 + (i % 4) * 40), c.px(24 + (i / 4) * 40), Color::rgb(0xFFFFFF));
    c.round(Rect{360, 120, 150, 32}, 16, Color::rgb(0x4D6BFE));
    c.border(Rect{360, 170, 150, 60}, 22, 1.5f, Color::rgb(0x4D6BFE));
    // icons.js (popup icons, with faded parts) in the border box, clipped to it
    const char *ic[] = {"lock", "power", "bell-off", "battery-charging"};
    c.push_clip(Rect{362, 172, 146, 56});
    for (int i = 0; i < 4; i++)
        if (pixman_image_t *m = glyph::mask(ic[i], int(18 * s), 1.5f, glyph::Set::Icons)) c.mask(m, c.px(372 + i * 34), c.px(191), Color::rgb(0xFFFFFF));
    c.pop_clip();
    // multi-line text: 3 lines at most, the last one cut
    TextBlock tb;
    tb.set("클립보드 카드: 여러 줄 텍스트가 단어 단위로 줄바꿈되고 Long English words wrap too, 日本語の文章も折り返します。", 12, Weight::Normal, s, 190, 3);
    tb.draw(c, 360, 244, Color::rgb(0xFFFFFF));
    auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
    // bidi order check: in "עברית שלום world" (RTL paragraph) the words must read right to left:
    // x(ע) > x(ש) > x(w)
    int fails = 0;
    {
        const char *s = "\xD7\xA2\xD7\x91\xD7\xA8\xD7\x99\xD7\xAA \xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D world";
        TextLayout t;
        t.set(s, 14, Weight::Normal, 1);
        float a = t.caret_x(0), b = t.caret_x(11), w = t.caret_x(20);
        bool ok = t.rtl() && a > b && b > w;
        printf("bidi he: rtl=%d x(first)=%.1f x(second)=%.1f x(world)=%.1f %s\n", t.rtl(), double(a), double(b), double(w), ok ? "PASS" : "FAIL");
        fails += !ok;
    }
    {
        TextBlock b;
        b.set("one two three four five six seven eight nine ten eleven twelve thirteen", 12, Weight::Normal, 1, 120, 3);
        bool ok = b.lines().size() == 3 && b.elided();
        for (auto &l : b.lines()) ok = ok && l.width() <= 120.5f;
        TextBlock k;
        k.set("中文设置中文设置中文设置中文设置中文设置", 12, Weight::Normal, 1, 60);
        ok = ok && k.lines().size() >= 2;
        printf("wrap: %zu lines elided=%d cjk=%zu lines %s\n", b.lines().size(), int(b.elided()), k.lines().size(), ok ? "PASS" : "FAIL");
        fails += !ok;
        bool gi = glyph::has("lock", glyph::Set::Icons) && glyph::has("search") && glyph::mask("bell-off", 18, 1.5f, glyph::Set::Icons);
        printf("icons.js glyphs %s\n", gi ? "PASS" : "FAIL");
        fails += !gi;
        // emoji ZWJ sequences shape to one glyph (heart on fire, couple with heart, shaking head)
        const char *zwj[] = {"\u2764\uFE0F\u200D\U0001F525", "\U0001F469\u200D\u2764\uFE0F\u200D\U0001F468", "\U0001F642\u200D\u2194\uFE0F"};
        TextLayout one; one.set("\U0001F525", 16, Weight::Normal, 1);
        bool zok = true;
        for (auto z : zwj) { TextLayout t; t.set(z, 16, Weight::Normal, 1); zok = zok && t.width() < one.width() * 1.2f; printf("zwj w=%.1f (one %.1f) ", double(t.width()), double(one.width())); }
        printf("%s\n", zok ? "PASS" : "FAIL");
        fails += !zok;
    }
    // second pass: glyph cache warm (into a scratch image)
    pixman_image_t *scratch = pixman_image_create_bits(PIXMAN_a8r8g8b8, W, H, nullptr, 0);
    Canvas c2(scratch, s);
    auto t1 = std::chrono::steady_clock::now();
    for (auto l : lines) { TextLayout t; t.set(l, 14, Weight::Normal, s, 300); c2.text(t, 16, 24, Color::rgb(0xFFFFFF)); }
    auto us2 = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t1).count();
    printf("cold %lld us, warm %lld us (9 lines)\n", (long long)us, (long long)us2);

    png_image p{};
    p.version = PNG_IMAGE_VERSION;
    p.width = unsigned(W); p.height = unsigned(H);
    p.format = PNG_FORMAT_BGRA;
    if (!png_image_write_to_file(&p, argv[1], 0, pixman_image_get_data(img), pixman_image_get_stride(img), nullptr)) return 1;
    return fails ? 1 : 0;
}
