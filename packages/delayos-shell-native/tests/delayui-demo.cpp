// 하는 일: libdelayui 위젯 모음 창 (개발/시험용). 모든 컨트롤, 10만 줄 목록, 격자, 탭, 메뉴, 대화상자,
//          토스트, 파일 선택 창, 끌어 놓기, 메모장 같은 여러 줄 편집기를 한 창에서 보여줘요.
// 부르는 곳: 손으로 실행 (/usr/lib/delayos/delayui-demo). 앱 만드는 사람의 본보기.
#include "core/i18n.h"
#include "core/dbus.h"
#include "core/launch.h"
#include "core/proc.h"
#include "gfx/canvas.h"
#include "gfx/glyphs.h"
#include "gfx/image.h"
#include "gfx/picture.h"
#include "wl/wl.h"
#include "ui/app.h"
#include "ui/controls.h"
#include "ui/edit.h"
#include "ui/portal.h"
#include "ui/theme.h"
#include "ui/window.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <malloc.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>
#include <unistd.h>
#include <linux/input-event-codes.h>
#include "core/loop.h"
#include <string>
#include <xkbcommon/xkbcommon-keysyms.h>

using namespace ds;
using namespace ds::ui;

namespace {
Window *g_win;
// for --selftest
SettingsRow *t_row7; Button *t_link;
Button *t_basic, *t_accent; Toggle *t_toggle; Slider *t_slider; Dropdown *t_drop; TextField *t_field;
ListView *t_list; GridView *t_grid; TextArea *t_area; std::string t_last;
Box *g_pages;
std::vector<NavItem *> g_nav;
PageTitle *g_title;

void show_page(int i) {
    for (size_t k = 0; k < g_pages->children().size(); k++) g_pages->children()[k]->set_visible(int(k) == i);
    for (size_t k = 0; k < g_nav.size(); k++) g_nav[k]->set_selected(int(k) == i);
    static const char *names[] = {"컨트롤", "목록", "격자", "편집기"};
    g_title->set_path({"데모", names[i]});
}

Widget *controls_page() {
    auto *sc = new Scroll;
    auto *col = column(12);
    col->padding(4, 24);
    sc->set_content(col);

    col->add<SectionHeader>("버튼", "grid");
    auto *r1 = col->adopt(row(8));
    auto *b = r1->add<Button>("기본");
    t_basic = b;
    b->clicked = [] { t_last = "basic"; g_win->toast("기본 버튼을 눌렀어요", "check"); };
    auto *a = r1->add<Button>("강조");
    t_accent = a;
    a->variant = Button::Accent;
    a->glyph = "plus";
    a->clicked = [] {
        auto *extra = new CheckBox("다시 묻지 않기");
        Dialog::open(g_win, "파일을 지울까요?", "지운 파일은 휴지통으로 가요. 휴지통에서 되돌릴 수 있어요.",
                     {"취소", "지우기"}, [](int i) { t_last = "dialog" + std::to_string(i); if (i == 1) g_win->toast("지웠어요", "trash"); }, 1, 0, extra);
    };
    r1->add<Button>("은은하게")->variant = Button::Subtle;
    r1->add<Button>("투명")->variant = Button::Ghost;
    r1->add<Button>("위험")->variant = Button::Danger;
    auto *chk = r1->add<Button>("켜고 끄기");
    chk->checkable = true;
    auto *dis = r1->add<Button>("꺼짐");
    dis->set_enabled(false);
    auto *ch = r1->add<Button>("더 보기");
    ch->chevron = true;
    ch->clicked = [ch] {
        Menu::popup(g_win, ch->rect.x, ch->rect.y + ch->rect.h + 4, {
            {"새 창", "window", "Ctrl+N", [] { g_win->toast("새 창"); }},
            {"열기…", "folder", "Ctrl+O", [] {
                portal::ChooserOptions o;
                o.title = "파일 열기";
                o.multiple = true;
                o.filters = {{"텍스트", {"*.txt", "*.md"}}, {"모든 파일", {"*"}}};
                portal::choose_file(o, [](std::vector<std::string> u) {
                    g_win->toast(u.empty() ? "취소했어요" : std::to_string(u.size()) + "개 골랐어요: " + portal::uri_to_path(u[0]), "file");
                });
            }},
            MenuItem::sep(),
            {"보기", "grid", "", {}, true, false, false, false, false, {
                {"큰 아이콘", "", "", [] {}, true, true, true},
                {"작은 아이콘", "", "", [] {}, true, true, false},
            }},
            {"지우기", "trash", "Del", [] {}, true, false, false, true},
        });
    };
    auto *r2 = col->adopt(row(4));
    r2->add<IconButton>("search", [] {}, "찾기");
    r2->add<IconButton>("settings", [] {}, "설정");
    auto *xb = r2->add<IconButton>("x", [] {}, "닫기");
    xb->danger_hover = true;

    col->add<SectionHeader>("설정 줄", "settings");
    auto *card = col->add<Card>();
    card->padding(0);
    auto *row1 = card->add<SettingsRow>("어두운 모드", "앱과 데스크톱을 어둡게 보여요", "moon");
    auto *tg = new Toggle(theme::get().dark);
    t_toggle = tg;
    row1->set_control(tg);
    auto *row2 = card->add<SettingsRow>("밝기", "", "sun");
    auto *sl = new Slider(0, 100, 70);
    t_slider = sl;
    row2->set_control(sl);
    auto *row3 = card->add<SettingsRow>("언어", "", "globe");
    t_drop = new Dropdown({"한국어", "English", "日本語", "العربية"}, 0, [](int i) { g_win->toast("언어 " + std::to_string(i)); });
    row3->set_control(t_drop);
    auto *row4 = card->add<SettingsRow>("보기", "", "list");
    row4->set_control(new Segmented({{"목록", "list"}, {"격자", "grid"}, {"자세히", ""}}, 0));
    auto *row5 = card->add<SettingsRow>("고급", "더 많은 설정", "sparkle");
    auto *row6 = card->add<SettingsRow>("소리", "테마 아이콘을 타일에 (tile_icon)");
    row6->tile_icon = "audio-volume-high";
    // 0.3.0-7: SRow card, two-line subtitle, link button
    t_row7 = card->add<SettingsRow>("드라이버", "그래픽 카드와 무선 랜 드라이버를 찾아서 설치해요.\n두 번째 줄은 줄바꿈(\\n)으로 시작해요. 넘치면 말줄임표로 잘려요.", "settings");
    t_row7->set_card(true);
    t_row7->set_subtitle_lines(2);
    t_link = new Button("드라이버 앱 열기");
    t_link->variant = Button::Link;
    t_row7->set_control(t_link);
    auto *row8 = card->add<SettingsRow>("한 줄 부제", "줄바꿈이\n있어도 한 줄에 공백으로 보여요", "list");
    auto *rb = new Button("다시 확인");
    rb->glyph = "view-refresh";   // a theme icon name: drawn as a tinted mask (0.3.0-8)
    row8->set_control(rb);
    row5->chevron = true;
    row5->clicked = [row5] { row5->highlight(); };

    col->add<SectionHeader>("선택과 진행", "check", true);
    auto *r3 = col->adopt(row(16));
    r3->add<CheckBox>("자동 저장", true);
    r3->add<CheckBox>("숨김 파일 보기", false);
    auto *pb = r3->add<ProgressBar>(.62f);
    pb->fixed_w = 160;
    pb->valign = Align::Center;
    auto *pi = r3->add<ProgressBar>();
    pi->indeterminate = true;
    pi->fixed_w = 160;
    pi->valign = Align::Center;

    col->add<SectionHeader>("글자 입력", "search", true);
    auto *r4 = col->adopt(row(8));
    auto *f1 = r4->add<TextField>("검색", [](const std::string &) {});
    t_field = f1;
    f1->glyph = "search";
    f1->clearable = true;
    f1->fixed_w = 260;
    auto *f2 = r4->add<TextField>("비밀번호");
    f2->password = true;
    f2->purpose = 8;
    f2->fixed_w = 200;
    auto *lab = col->add<Label>("여러 줄 글: 한국어 English العربية עברית 日本語 हिन्दी ภาษาไทย 😀 — 긴 줄은 창 너비에 맞춰 줄이 바뀌어요. "
                                "The quick brown fox jumps over the lazy dog.", 13);
    lab->wrap = true;
    lab->tone = Tone::Secondary;
    return sc;
}

Widget *list_page() {
    auto *lv = new ListView;
    t_list = lv;
    lv->multi = true;
    lv->row_h = 32;
    lv->pad_top = 4;
    lv->count = [] { return 100000; };
    lv->paint_row = [](Canvas &c, int i, const Rect &r, const ListView::RowState &st) {
        const auto &t = theme::get();
        Rect in{r.x + 8, r.y, r.w - 16, r.h};
        draw_row_bg(c, in, st);
        draw_glyph(c, i % 7 == 0 ? "folder" : "file", in.x + 18, in.y + 16, 16, t.text2());
        static TextLayout l;
        std::string s = (i % 7 == 0 ? "폴더 " : "파일 ") + std::to_string(i) + (i % 7 == 0 ? "" : ".txt");
        l.set(s, 13, Weight::Normal, c.scale(), in.w - 140);
        c.text(l, in.x + 36, in.y + (in.h - l.height()) / 2 + l.ascent(), t.text1());
        l.set(std::to_string((i * 37) % 999) + " KB", 12, Weight::Normal, c.scale());
        c.text(l, in.x + in.w - 12 - l.width(), in.y + (in.h - l.height()) / 2 + l.ascent(), t.text3());
    };
    lv->activated = [](int i) { t_last = "act" + std::to_string(i); g_win->toast(std::to_string(i) + " 열기", "file"); };
    lv->context = [lv](int i, float x, float y) {
        Menu::popup(g_win, x, y, {
            {"열기", "file", "Enter", [i] { g_win->toast(std::to_string(i) + " 열기"); }, i >= 0},
            {"복사", "copy", "Ctrl+C", [] {}, i >= 0},
            MenuItem::sep(),
            {std::to_string(lv->selection().size()) + "개 선택됨", "", "", {}, false},
        });
    };
    lv->drag_start = [lv](int i) {
        std::string uris;
        for (int k : lv->selection()) uris += "file:///tmp/demo-" + std::to_string(k) + ".txt\r\n";
        if (uris.empty()) uris = "file:///tmp/demo-" + std::to_string(i) + ".txt\r\n";
        Wl::get().start_drag(g_win, {{"text/uri-list", uris}, {"text/plain;charset=utf-8", uris}});
        return true;
    };
    lv->stretch = 1;
    return lv;
}

Widget *grid_page() {
    auto *gv = new GridView;
    t_grid = gv;
    gv->cell_w = 96;
    gv->row_h = 104;
    gv->gap = 8;
    gv->cell_gap = 8;
    gv->pad_top = 8;
    gv->count = [] { return 5000; };
    static const char *icons[] = {"org.kde.dolphin", "firefox", "steam", "org.delayos.settings", "utilities-terminal",
                                  "folder", "text-x-generic", "image-x-generic"};
    gv->paint_row = [](Canvas &c, int i, const Rect &r, const ListView::RowState &st) {
        const auto &t = theme::get();
        draw_row_bg(c, r, st);
        draw_icon(c, icons[i % 8], {r.x + 24, r.y + 10, 48, 48});
        static TextLayout l;
        l.set(std::string(icons[i % 8]) + " " + std::to_string(i), 12, Weight::Normal, c.scale(), r.w - 8);
        c.text(l, r.x + (r.w - l.width()) / 2, r.y + 74 + l.ascent(), t.text1());
    };
    gv->activated = [](int i) { g_win->toast("격자 " + std::to_string(i)); };
    return gv;
}

Widget *editor_page() {
    auto *col = column(8);
    auto *tabs = col->add<TabStrip>();
    tabs->tabs = {{"메모.txt", "file-text"}, {"할 일.md", "file-text", "", true}, {"새 문서", "file-plus"}};
    tabs->close_requested = [tabs](int i) {
        if (tabs->tabs.size() <= 1) return;
        tabs->tabs.erase(tabs->tabs.begin() + i);
        tabs->current = std::min(tabs->current, int(tabs->tabs.size()) - 1);
        tabs->changed();
    };
    tabs->add_requested = [tabs] { tabs->tabs.push_back({"새 문서", "file-plus"}); tabs->current = int(tabs->tabs.size()) - 1; tabs->changed(); };
    tabs->move_requested = [tabs](int a, int b) { std::swap(tabs->tabs[size_t(a)], tabs->tabs[size_t(b)]); tabs->current = b; };
    auto *ed = col->add<TextArea>();
    t_area = ed;
    ed->stretch = 1;
    ed->placeholder = "여기에 적어요…";
    std::string sample;
    for (int i = 1; i <= 2000; i++)
        sample += std::to_string(i) + "번째 줄: 한글 입력, 선택, 복사/붙여넣기, 되돌리기, 찾기를 시험해요. Lorem ipsum dolor sit amet.\n";
    ed->set_text(sample);
    auto *status = col->add<Label>("1줄, 1칸", 12);
    status->tone = Tone::Muted;
    ed->cursor_moved = [ed, status] { status->set_text(std::to_string(ed->line()) + "줄, " + std::to_string(ed->column()) + "칸"); };
    return col;
}
// ---------------------------------------------------------------- --selftest: input through the window, checked
int t_fail = 0;
void check(bool ok, const char *what) {
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) t_fail++;
}
void click(Widget *w, int b = BTN_LEFT, float fx = .5f, float fy = .5f) {
    float x = w->rect.x + w->rect.w * fx, y = w->rect.y + w->rect.h * fy;
    g_win->pointer_motion(x, y);
    g_win->pointer_button(uint32_t(b), true, x, y);
    g_win->pointer_button(uint32_t(b), false, x, y);
}
void key(uint32_t sym, const char *text = "", bool ctrl = false, bool shift = false) {
    KeyEvent e{};
    e.sym = sym;
    e.keycode = 1;
    snprintf(e.utf8, sizeof e.utf8, "%s", text);
    e.pressed = true;
    e.ctrl = ctrl;
    e.shift = shift;
    g_win->key(e);
    e.pressed = false;
    g_win->key(e);
}
void type(const char *s) {
    for (const char *p = s; *p; p++) { char b[2] = {*p, 0}; key(uint32_t(uint8_t(*p)), b); }
}
// G2: a window an app keeps in a global (the shell's notification island) is destroyed after the library's
// own statics at exit; it must not abort there
std::unique_ptr<Window> g_exit_win;
std::vector<std::function<void()>> g_steps;
void run_steps(size_t i) {
    if (i >= g_steps.size()) {
        g_exit_win = std::make_unique<Window>("exit", "org.delayos.delayui-exit", 300, 200);
        g_exit_win->set_root(new Label("exit"));
        g_exit_win->show();
        // quit once it has drawn (its idle-free timer is then armed)
        Loop::get().after(600, [] { printf("selftest: %d failed\n", t_fail); fflush(stdout); app::quit(t_fail ? 1 : 0); });
        return;
    }
    g_steps[i]();
    fflush(stdout);
    Loop::get().after(250, [i] { run_steps(i + 1); });
}
void selftest() {
    auto &S = g_steps;
    // ---- 0.2: processes, pictures, canvas paths, clipboard items, scrolling menus, KWin script, overlay window
    static std::vector<std::string> lines;
    static int code = -99;
    static picture::Ptr async_img;
    static bool async_done = false, kwin_ok = false, kwin_done = false;
    static Window *ov = nullptr;
    S.push_back([] {
        proc::Options o;
        o.on_line = [](const std::string &l) { lines.push_back(l); };
        o.on_exit = [](int c) { code = c; };
        proc::spawn({"sh", "-c", "echo one; printf '10%%\\r20%%\\r'; echo two >&2; exit 3"}, std::move(o));
        const char *im = getenv("DELAYUI_TEST_IMAGES");   // "png jpg webp gif svg" paths from the test script
        if (im) {
            std::string first = im;
            first = first.substr(0, first.find(' '));
            picture::load_async(first, 64, 64, picture::Fit::Fit, [](picture::Ptr p) { async_img = p; async_done = true; });
        }
        bus::kwin_script("delayui-selftest", "print('delayui');", [](bool ok) { kwin_ok = ok; kwin_done = true; });
    });
    S.push_back([] {
        bool ok = lines.size() == 4 && lines[0] == "one" && lines[1] == "10%" && lines[2] == "20%" && lines[3] == "two";
        if (!ok) { printf("  lines:"); for (auto &l : lines) printf(" [%s]", l.c_str()); printf("\n"); }
        check(ok, "process: lines (\\n, \\r, stderr merged)");
        check(code == 3, "process: exit code");
        const char *im = getenv("DELAYUI_TEST_IMAGES");
        if (im) {
            check(async_done && async_img && std::max(async_img->w(), async_img->h()) == 64, "picture: async decode");
            std::string all = im;
            size_t s = 0;
            while (s < all.size()) {
                size_t e = all.find(' ', s);
                std::string p = all.substr(s, e == std::string::npos ? std::string::npos : e - s);
                s = e == std::string::npos ? all.size() : e + 1;
                if (p.empty()) continue;
                int w = 0, h = 0;
                picture::Ptr i = picture::load(p, 100, 60, picture::Fit::Fit);
                picture::Ptr c = picture::load(p, 50, 50, picture::Fit::Cover);
                bool sz = picture::size_of(p, w, h);
                std::string what = "picture: " + p.substr(p.rfind('.') + 1);
                check(i && (i->w() == 100 || i->h() == 60) && i->w() <= 100 && i->h() <= 60 && c && c->w() == 50 && c->h() == 50 && sz && w > 0,
                      what.c_str());
                if (pixman_image_t *lf = icon::load_file(p.c_str(), 48, 48)) {
                    check(pixman_image_get_width(lf) == 48 && pixman_image_get_height(lf) == 48, (what + " icon::load_file").c_str());
                    pixman_image_unref(lf);
                } else check(false, (what + " icon::load_file").c_str());
                if (p.size() > 4 && (p.compare(p.size() - 4, 4, ".gif") == 0 || p.compare(p.size() - 5, 5, ".webp") == 0)) {
                    picture::AnimPtr a = picture::load_animation(p, 40, 40);
                    if (a) printf("  %s: %zu frame(s)\n", p.c_str(), a->frames.size());
                    check(a && !a->frames.empty(), (what + " animation").c_str());
                }
            }
        }
        check(kwin_done && kwin_ok, "KWin script load + run");
        {   // 0.3.0-10: the file is still there after run() answered (KWin 6 reads it later)
            const char *rt = getenv("XDG_RUNTIME_DIR");
            std::string cmd = std::string("ls ") + (rt ? rt : "/tmp") + "/delayui-kwin-*.js >/dev/null 2>&1";
            check(kwin_ok && system(cmd.c_str()) == 0, "KWin script file kept after run");
        }
        trim_caches();   // 0.3.0-11: everything is drawn again from scratch on the next paint
        g_win->root()->update();
        bus::kwin_script_unload("delayui-selftest");
        // canvas paths on a 100x100 image
        pixman_image_t *img = pixman_image_create_bits(PIXMAN_a8r8g8b8, 100, 100, nullptr, 0);
        auto px = [img](int x, int y) { return pixman_image_get_data(img)[y * 100 + x]; };
        {
            Canvas c(img, 1);
            c.stroke({{10, 50}, {90, 50}}, 10, Color::rgb(0xff0000), Cap::Butt);
        }
        check(px(50, 50) == 0xffff0000 && px(50, 40) == 0 && px(5, 50) == 0, "canvas: stroke, butt caps");
        {
            Canvas c(img, 1);
            c.stroke({{10, 80}, {90, 80}}, 10, Color::rgb(0x00ff00), Cap::Round);
        }
        check(px(7, 80) != 0 && px(50, 80) == 0xff00ff00, "canvas: round caps");
        {
            Canvas c(img, 1);
            c.fill_src({0, 0, 100, 30}, Color::rgb(0xffffff));
            c.polygon({{0, 0}, {100, 0}, {100, 30}, {0, 30}}, Color::rgb(0x808080), Blend::Multiply);
        }
        uint32_t g = px(50, 15);
        check(((g >> 16) & 0xff) >= 0x7e && ((g >> 16) & 0xff) <= 0x82 && (g >> 24) == 0xff, "canvas: multiply blend");
        pixman_image_t *m = Canvas::polygon_mask({{{0, 0}, {40, 0}, {0, 40}}}, 40, 40);
        auto mp = [m](int x, int y) { return reinterpret_cast<uint8_t *>(pixman_image_get_data(m))[y * pixman_image_get_stride(m) + x]; };
        check(mp(5, 5) == 255 && mp(35, 35) == 0 && mp(19, 20) > 0 && mp(19, 20) < 255, "canvas: polygon mask (anti-aliased edge)");
        pixman_image_unref(m);
        // 1 px row clips, 52 of them, inside a damage region (a gradient drawn row by row; S2)
        for (float sc : {1.f, 1.25f, 2.f}) {
            pixman_image_t *im2 = pixman_image_create_bits(PIXMAN_a8r8g8b8, 200, 200, nullptr, 0);
            pixman_region32_t dmg;
            pixman_region32_init_rect(&dmg, 0, 0, 200, 200);
            {
                Canvas c(im2, sc);
                c.clip(&dmg);
                for (int y = 0; y < 52; y++) {
                    c.push_clip({10, 10.4f + float(y), 60, 1});
                    c.round({10, 10.4f, 60, 52}, 12, Color::rgb(0xff0000));
                    c.pop_clip();
                }
            }
            int bx = int(40 * sc), by = int((10.4f + 50.5f) * sc);
            uint32_t v = pixman_image_get_data(im2)[by * (pixman_image_get_stride(im2) / 4) + bx];
            char what[64];
            snprintf(what, sizeof what, "canvas: 52 row clips reach the bottom (x%.2f)", double(sc));
            check(v == 0xffff0000, what);
            pixman_region32_fini(&dmg);
            pixman_image_unref(im2);
        }
        // a round image (avatar): corners stay empty, the middle is drawn
        {
            pixman_image_t *src = pixman_image_create_bits(PIXMAN_a8r8g8b8, 56, 56, nullptr, 0);
            pixman_color_t blue{0, 0, 0xffff, 0xffff};
            pixman_image_t *solid = pixman_image_create_solid_fill(&blue);
            pixman_image_composite32(PIXMAN_OP_SRC, solid, nullptr, src, 0, 0, 0, 0, 0, 0, 56, 56);
            pixman_image_unref(solid);
            pixman_image_t *im3 = pixman_image_create_bits(PIXMAN_a8r8g8b8, 80, 80, nullptr, 0);
            { Canvas c(im3, 1); c.image_round(src, 10, 10, 28); }
            auto p3 = [im3](int x, int y) { return pixman_image_get_data(im3)[y * 80 + x]; };
            check(p3(38, 38) == 0xff0000ff && p3(11, 11) == 0 && p3(65, 65) == 0 && p3(38, 11) != 0, "canvas: round image (avatar circle)");
            pixman_image_unref(im3);
            pixman_image_unref(src);
        }
        // a row with a fixed child and a stretch wrapping label: as tall as the label at the width that is left
        {
            auto *r = row(10);
            auto *fx = new Spacer(200, 0);
            fx->fixed_h = 10;
            auto *lb = new Label("one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen sixteen");
            lb->wrap = true;
            lb->stretch = 1;
            r->adopt(fx);
            r->adopt(lb);
            float h_row = r->measure(400).h, h_lab = lb->measure(190).h;
            check(h_row >= h_lab - .5f && h_lab > lb->measure(400).h, "box: a row measures its wrapping stretch label at the width left");
            delete r;
        }
        // DelaySys glyph files and icons by size
        if (const char *ti = getenv("DELAYUI_TEST_ICONS"))   // "name:px name:px": theme icons that must resolve (symbolic, small-only sizes)
            for (std::string all = ti, n; !all.empty();) {
                size_t e = all.find(' ');
                n = all.substr(0, e);
                all = e == std::string::npos ? std::string() : all.substr(e + 1);
                size_t c = n.find(':');
                if (c == std::string::npos) continue;
                check(icon::get(n.substr(0, c), atoi(n.c_str() + c + 1)) != nullptr, ("icon: " + n).c_str());
            }
        for (const char *g : {"more", "more-vertical"}) {   // dots: "M5 12h.01" (the ··· button)
            pixman_image_t *gm = glyph::mask(g, 24, 2.f, glyph::Set::UI);
            int cx = g[4] ? 12 : 5, cy = g[4] ? 5 : 12;
            uint8_t a = gm ? reinterpret_cast<uint8_t *>(pixman_image_get_data(gm))[cy * pixman_image_get_stride(gm) + cx] : 0;
            check(a > 128, (std::string("glyph: ") + g + " dots drawn").c_str());
        }
        {   // G27: at 16 px a dot of the ··· button holds about two pixels of ink (r = stroke / 2 was about one: looked disabled)
            pixman_image_t *gm = glyph::mask("more", 16, 2.f, glyph::Set::UI);
            int sum = 0;
            if (gm) for (int y = 5; y <= 10; y++) for (int x = 1; x <= 6; x++) sum += reinterpret_cast<uint8_t *>(pixman_image_get_data(gm))[y * pixman_image_get_stride(gm) + x];
            std::fprintf(stderr, "G27 dot ink at 16 px: %d\n", sum);
            check(sum > 600, "glyph: more dots solid at 16 px");
        }
        check(glyph::has("font", glyph::Set::UI) == (access("/usr/share/delayos/apps/syskit/qml/DelaySys/glyphs/font.svg", R_OK) == 0), "glyph: DelaySys file glyphs (font)");
        pixman_image_unref(img);
        // clipboard items
        Wl::get().set_clipboard_items({{"image/png", std::string("\x89PNG-test", 9)}, {"text/plain;charset=utf-8", "hi"}});
        check(Wl::get().owns_clipboard(), "clipboard: owned");
        std::string got;
        Wl::get().paste_mime({"image/png"}, [&got](const std::string &, const std::string &d) { got = d; });
        check(got.size() == 9, "clipboard: image/png item");
        // a 1000-item dropdown scrolls and opens on its current item
        std::vector<std::string> many;
        for (int i = 0; i < 1000; i++) many.push_back(std::to_string(i));
        t_drop->set_items(many);
        t_drop->set_current(500);
        click(t_drop);
    });
    S.push_back([] {
        check(g_win->overlays().size() == 1 && g_win->overlays().back()->rect.h <= 360.5f, "dropdown list capped at 360");
        if (!g_win->overlays().empty()) {
            Rect m = g_win->overlays().back()->rect, d = t_drop->rect;
            check(std::fabs(m.y - (d.y + d.h + 4)) < 1.f || std::fabs(m.y + m.h - (d.y - 4)) < 1.f, "dropdown list attached to its combo (0.3.0-14)");
        }
        key(XKB_KEY_Down);
        key(XKB_KEY_Return);
    });
    S.push_back([] {
        check(t_drop->current() == 501, "dropdown opens on its item, arrows from there");
        t_drop->set_items({"한국어", "English", "日本語", "العربية"});
        t_drop->set_current(0);
        ov = new Window("delayui-test-overlay", Window::FullScreenOverlay, false);
        ov->bg = Color::black(.3f);
        ov->show();
        ov->set_input_passthrough(true);
        g_win->raise();
    });
    S.push_back([] {
        check(ov->visible() && ov->width() > 600, "overlay window: full screen layer");
        ov->hide();
        delete ov;
        ov = nullptr;
    });
    S.push_back([] {
        // 0.3.0-14: Cancel left, the action right, whatever order the app gives
        Dialog::open(g_win, "order", "", {"지우기", "취소"}, [](int i) { t_last = "order" + std::to_string(i); }, 0, 1);
    });
    S.push_back([] {
        std::vector<Button *> bs;
        // the button row is the dialog's last child: a spacer, then the buttons
        if (!g_win->overlays().empty() && !g_win->overlays().back()->children().empty()) {
            auto &row = g_win->overlays().back()->children().back()->children();
            for (size_t k = 1; k < row.size(); k++) bs.push_back(static_cast<Button *>(row[k]));
        }
        check(bs.size() == 2 && bs[0]->variant == Button::Default && bs[1]->variant == Button::Accent && bs[0]->rect.x < bs[1]->rect.x, "dialog: Cancel left, action right");
        key(XKB_KEY_Escape);
    });
    S.push_back([] { check(t_last == "order1" && g_win->overlays().empty(), "dialog: Escape still answers Cancel's index"); });
    S.push_back([] {
        // N7: a dialog with a prefilled, selected field closes at the first Escape
        auto *tf = new TextField();
        tf->set_text("42");
        Dialog::open(g_win, "줄 이동", "", {"이동", "취소"}, [](int i) { t_last = "n7-" + std::to_string(i); }, 0, 1, tf);
        g_win->set_focus(tf);
        tf->select_all();
    });
    S.push_back([] { key(XKB_KEY_Escape); });
    S.push_back([] { check(t_last == "n7-1" && g_win->overlays().empty(), "dialog: one Escape closes it with the field text selected"); });
    S.push_back([] {
        // UI-test 30: a KDE symbolic icon (currentColor + ColorScheme-Text style) draws in its colour, not black
        const char *svg = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"16\" height=\"16\"><style>.ColorScheme-Text { color:#10a020; }</style>"
                          "<rect class=\"ColorScheme-Text\" x=\"0\" y=\"0\" width=\"16\" height=\"16\" fill=\"currentColor\"/></svg>";
        std::string f = "/tmp/delayui-cc-" + std::to_string(getpid()) + ".svg";
        if (FILE *o = fopen(f.c_str(), "w")) { fputs(svg, o); fclose(o); }
        uint32_t a = 0, b = 0;
        if (pixman_image_t *im = icon::load_file(f.c_str(), 16, 16)) { a = pixman_image_get_data(im)[8 * 16 + 8]; pixman_image_unref(im); }
        if (picture::Ptr p = picture::load(f, 16, 16, picture::Fit::Fit)) b = pixman_image_get_data(p->img)[8 * 16 + 8];
        unlink(f.c_str());
        auto green = [](uint32_t px) { return (px >> 24) > 200 && ((px >> 8) & 255) > 140 && ((px >> 16) & 255) < 60; };
        if (!green(a) || !green(b)) printf("  currentColor px %08x %08x\n", a, b);
        check(green(a) && green(b), "svg: currentColor takes the ColorScheme-Text colour (icon + picture)");
    });
    S.push_back([] { click(t_basic); check(t_last == "basic", "button click"); });
    S.push_back([] { bool was = t_toggle->checked(); click(t_toggle, BTN_LEFT, .9f); check(t_toggle->checked() != was, "toggle click"); });
    S.push_back([] {
        click(t_slider, BTN_LEFT, .25f);
        check(t_slider->value() > 15 && t_slider->value() < 35, "slider press at 25 %");
        t_slider->focus();
        float v = t_slider->value();
        key(XKB_KEY_Right);
        check(t_slider->value() > v, "slider arrow key");
    });
    S.push_back([] { click(t_drop); check(g_win->overlays().size() == 1, "dropdown opens a menu"); });
    S.push_back([] { key(XKB_KEY_Down); key(XKB_KEY_Return); });   // the menu opens on the current item (0)
    S.push_back([] { check(t_drop->current() == 1 && g_win->overlays().empty(), "dropdown keyboard choice"); });
    S.push_back([] { t_field->ensure_visible(); });
    S.push_back([] {
        printf("  field rect %.0f,%.0f %.0fx%.0f window %dx%d\n", t_field->rect.x, t_field->rect.y, t_field->rect.w, t_field->rect.h, g_win->width(), g_win->height());
        click(t_field, BTN_LEFT, .3f);
        check(g_win->focused() == t_field, "field takes focus on click");
        type("abc def");
        check(t_field->text() == "abc def", "typing");
        key(XKB_KEY_BackSpace, "", true);
        check(t_field->text() == "abc ", "ctrl+backspace deletes a word");
        t_field->ime_preedit("한", 3);
        t_field->ime_commit("한글");
        t_field->ime_preedit("", -1);
        check(t_field->text() == "abc 한글", "input method commit");
        key(XKB_KEY_z, "", true);
        check(t_field->text() == "abc ", "undo");
        key(XKB_KEY_a, "", true);
        key(XKB_KEY_c, "", true);
        key(XKB_KEY_Delete);
        check(t_field->text().empty(), "select all + delete");
        key(XKB_KEY_v, "", true);   // the paste is asynchronous (our own selection: at once)
    });
    S.push_back([] { check(t_field->text() == "abc ", "copy + paste through the clipboard"); });
    S.push_back([] { t_accent->ensure_visible(); });   // the field tests may have scrolled the page
    S.push_back([] { click(t_accent); check(g_win->overlays().size() == 1, "dialog opens"); });
    S.push_back([] { key(XKB_KEY_Escape); });
    S.push_back([] {
        check(g_win->overlays().empty() && t_last == "dialog0", "dialog: Escape = cancel");
        if (t_last != "dialog0") printf("  t_last=%s overlays=%zu\n", t_last.c_str(), g_win->overlays().size());
    });
    S.push_back([] { key(XKB_KEY_Tab); Widget *a = g_win->focused(); key(XKB_KEY_Tab); check(a && g_win->focused() && g_win->focused() != a && g_win->keyboard_focus_visible(), "Tab moves the focus"); });
    S.push_back([] { show_page(1); });
    S.push_back([] {
        Rect r5 = t_list->row_rect(5), r9 = t_list->row_rect(9);
        g_win->pointer_motion(r5.x + 40, r5.y + 10);
        g_win->pointer_button(BTN_LEFT, true, r5.x + 40, r5.y + 10);
        g_win->pointer_button(BTN_LEFT, false, r5.x + 40, r5.y + 10);
        check(t_list->selection() == std::vector<int>{5}, "list click selects");
        key(XKB_KEY_Down, "", false, true);
        key(XKB_KEY_Down, "", false, true);
        check(t_list->selection().size() == 3 && t_list->current() == 7, "shift+down extends");
        g_win->pointer_button(BTN_LEFT, true, r9.x + 40, r9.y + 10);
        g_win->pointer_button(BTN_LEFT, false, r9.x + 40, r9.y + 10);
        g_win->pointer_button(BTN_LEFT, true, r9.x + 40, r9.y + 10);
        g_win->pointer_button(BTN_LEFT, false, r9.x + 40, r9.y + 10);
        check(t_last == "act9", "double click activates");
        g_win->pointer_axis(0, 15);
        check(t_list->offset() > 0, "wheel scrolls");
        key(XKB_KEY_End);
        check(t_list->current() == 99999 && t_list->offset() > 3000000, "End goes to row 99 999");
        key(XKB_KEY_a, "", true);
        check(t_list->selection().size() == 100000, "ctrl+A selects 100 000 rows");
    });
    S.push_back([] {
        Rect r = t_list->row_rect(t_list->current());
        g_win->pointer_motion(r.x + 40, r.y + 10);
        g_win->pointer_button(BTN_RIGHT, true, r.x + 40, r.y + 10);
        g_win->pointer_button(BTN_RIGHT, false, r.x + 40, r.y + 10);
        check(g_win->overlays().size() == 1, "right click opens the context menu");
    });
    S.push_back([] { key(XKB_KEY_Escape); });
    S.push_back([] { check(g_win->overlays().empty(), "Escape closes the menu"); show_page(2); });
    S.push_back([] {
        Rect c3 = t_grid->row_rect(3);
        check(c3.x > t_grid->rect.x + 100, "grid: cells side by side");
        g_win->pointer_button(BTN_LEFT, true, c3.x + 20, c3.y + 20);
        g_win->pointer_button(BTN_LEFT, false, c3.x + 20, c3.y + 20);
        check(t_grid->current() == 3, "grid click");
        key(XKB_KEY_Right);
        check(t_grid->current() == 4, "grid arrow right");
        show_page(3);
    });
    S.push_back([] {
        click(t_area, BTN_LEFT, .3f, .05f);
        key(XKB_KEY_Home, "", true);
        type("XY");
        key(XKB_KEY_Return);
        check(t_area->text().rfind("XY\n1번째", 0) == 0, "editor typing + Enter");
        check(t_area->line() == 2 && t_area->column() == 1, "editor line/column");
        key(XKB_KEY_z, "", true);
        key(XKB_KEY_z, "", true);
        check(t_area->text().rfind("1번째", 0) == 0, "editor undo");
        check(t_area->find("2000번째"), "editor find");
        check(t_area->line() == 2000, "find moves to line 2000");
        key(XKB_KEY_Up);
        check(t_area->line() == 1999, "editor arrow up");
    });
    S.push_back([] {
        check(g_win->active(), "window: active() while it has the keyboard");
        check(t_row7->card() && t_row7->subtitle_lines() == 2 && t_row7->rect.h > 58.5f, ("SettingsRow card + 2-line subtitle: h = " + std::to_string(t_row7->rect.h)).c_str());
        check(t_link->variant == Button::Link && t_link->rect.w > 60, "Button Link variant laid out");
        if (const char *on = getenv("DELAYUI_TEST_ON"))   // the Toggle label in the session language (English msgid + catalog)
            check(t_toggle->on_text == on, ("i18n: Toggle on = " + t_toggle->on_text).c_str());
        if (const char *ea = getenv("DELAYUI_TEST_ACCENT")) {   // "#RRGGBB" the Qt palette highlight shows
            const Color &a = theme::get().accent;
            char got[8];
            snprintf(got, sizeof got, "#%02X%02X%02X", a.r, a.g, a.b);
            if (strcasecmp(got, ea)) printf("  accent %s, want %s\n", got, ea);
            check(!strcasecmp(got, ea), "theme: accent = the Qt palette highlight");
        }
        // size memory in a private state dir: written as winmem.py writes it, read back
        std::string dir = "/tmp/delayui-st-" + std::to_string(getpid());
        setenv("XDG_STATE_HOME", dir.c_str(), 1);
        g_win->remember_size("org.delayos.SelfTest");
        g_win->resized();
        g_win->save_size();
        std::string got;
        if (FILE *fp = fopen((dir + "/delayos/windows.json").c_str(), "re")) { char b[256]; size_t n = fread(b, 1, sizeof b - 1, fp); b[n] = 0; got = b; fclose(fp); }
        char want[96];
        snprintf(want, sizeof want, "{\"org.delayos.SelfTest\": {\"w\": %d, \"h\": %d, \"max\": false}}", g_win->width(), g_win->height());
        if (got.rfind(want, 0) != 0) printf("  windows.json: %s\n", got.c_str());
        check(got.rfind(want, 0) == 0, "window: size saved to windows.json");
        unlink((dir + "/delayos/windows.json").c_str());
        rmdir((dir + "/delayos").c_str());
        rmdir(dir.c_str());
        g_win->remember_size("");   // forget it: nothing is written when the demo closes
    });
    // content zoom: layout at w / z, input in surface units divided by z, Ctrl+wheel steps
    static float zw0;
    S.push_back([] { zw0 = g_win->root()->rect.w; g_win->enable_zoom_keys(.8f, 1.5f); g_win->set_zoom(1.5f); });
    S.push_back([] {
        float w1 = g_win->root()->rect.w;
        check(std::fabs(w1 - float(g_win->width()) / 1.5f) < 1.5f && w1 < zw0, "zoom: content laid out at the zoomed size");
        Rect r = g_nav[1]->rect;   // click it where it is on screen (surface units)
        float x = (r.x + r.w / 2) * 1.5f, y = (r.y + r.h / 2) * 1.5f;
        g_win->pointer_motion(x, y);
        g_win->pointer_button(BTN_LEFT, true, x, y);
        g_win->pointer_button(BTN_LEFT, false, x, y);
        check(g_nav[1]->selected, "zoom: a click hits the zoomed widget");
        key(XKB_KEY_minus, "-", true);
        check(std::fabs(g_win->zoom() - 1.4f) < .01f, "zoom: Ctrl+- steps down");
        key(XKB_KEY_0, "0", true);
        g_win->enable_zoom_keys(0, 0);
        show_page(0);
    });
    S.push_back([] { check(g_win->zoom() == 1.f && std::fabs(g_win->root()->rect.w - zw0) < 1.5f, "zoom: Ctrl+0 back to 1"); });
    // a fixed-size dialog (min = max): KWin does not maximise it
    static Window *fix;
    S.push_back([] {
        fix = new Window("fixed", "org.delayos.delayui-fixed", 420, 300);
        fix->set_min_size(420, 300);
        fix->set_max_size(420, 300);
        fix->set_root(new Label("fixed"));
        fix->show();
    });
    S.push_back([] { fix->set_maximized(true); });
    S.push_back([] {});
    S.push_back([] {
        if (fix->width() != 420 || fix->height() != 300) printf("  fixed window %dx%d max=%d\n", fix->width(), fix->height(), int(fix->maximized()));
        check(fix->width() == 420 && fix->height() == 300, "window: set_max_size keeps a fixed dialog from maximising");
        // 0.3.0-9: grow it like a QML height binding: min first (min > old max: the library sends both
        // in one commit, max raised), then max, then set_size on the mapped window
        fix->set_min_size(420, 380);
        fix->set_max_size(420, 380);
        fix->set_size(420, 380);
    });
    S.push_back([] {});
    S.push_back([] {
        printf("  grown window %dx%d root %.0fx%.0f\n", fix->width(), fix->height(), fix->root()->rect.w, fix->root()->rect.h);
        check(fix->width() == 420 && fix->height() == 380 && fix->root()->rect.h > 300, "window: set_size on a mapped window (min then max, no invalid_size)");
        delete fix;
        fix = nullptr;
    });
    // 0.3.0-14: a min size bigger than the screen is held to the work area (configure_bounds)
    S.push_back([] {
        fix = new Window("big", "org.delayos.delayui-big", 800, 600);
        fix->set_min_size(3000, 2000);
        fix->set_root(new Label("big"));
        fix->show();
    });
    S.push_back([] {});
    S.push_back([] {});
    S.push_back([] {
        printf("  big window %dx%d\n", fix->width(), fix->height());
        check(fix->width() > 0 && fix->width() < 3000 && fix->height() < 2000, "window: min size held inside the work area");
        delete fix;
        fix = nullptr;
    });
}
} // namespace

int main(int argc, char **argv) {
    // DELAYUI_DEMO_MIN: one plain window (label + button) to measure the fixed cost of a libdelayui window;
    // the malloc heap in use is printed at each step
    bool mini = getenv("DELAYUI_DEMO_MIN");
    auto heap = [](const char *at) { struct mallinfo2 m = mallinfo2(); fprintf(stderr, "heap %-12s in use %.2f MB, arena %.2f MB, mmap %.2f MB\n", at, m.uordblks / 1048576.0, m.arena / 1048576.0, m.hblkhd / 1048576.0); };
    if (mini) heap("start");
    if (!app::init(argc, argv)) return 1;
    if (mini) {
        heap("init");
        auto *mw = new Window("최소 창", "org.delayos.delayui-min", 640, 420);
        // DELAYUI_DEMO_MAXCYCLE: remembered size; maximize at 1.5 s, restore at 3 s, quit at 4.5 s (K15)
        if (getenv("DELAYUI_DEMO_MAXCYCLE")) {
            mw->remember_size("org.delayos.delayui-min");
            // 2: only reopen with the remembered size; 3: stay open (KWin maximizes, restores and closes it)
            int mode = atoi(getenv("DELAYUI_DEMO_MAXCYCLE"));
            if (mode == 1) Loop::get().after(1500, [mw] { mw->set_maximized(true); });
            if (mode == 1) Loop::get().after(3000, [mw] { mw->set_maximized(false); });
            if (mode != 3) Loop::get().after(mode == 1 ? 4500 : 3000, [mw] { delete mw; app::quit(0); });
        }
        // DELAYUI_DEMO_MIN=WxH: that size; the window size printed every second (scale-change test, G14)
        if (int a, b; sscanf(getenv("DELAYUI_DEMO_MIN"), "%dx%d", &a, &b) == 2) {
            mw->set_size(a, b);
            static std::function<void()> tick;
            tick = [mw] { fprintf(stderr, "size %dx%d\n", mw->width(), mw->height()); Loop::get().after(1000, tick); };
            Loop::get().after(1000, tick);
        }
        // DELAYUI_DEMO_INHIBIT=1: the compositor's shortcuts (Alt+F4) come to this window (M17); keys are printed
        if (getenv("DELAYUI_DEMO_INHIBIT")) mw->set_shortcuts_inhibit(true);
        auto *c = column(12);
        c->padding(24, 24);
        c->add<Label>("한글 Hello 0123", 14.f);
        c->add<Button>("확인");
        mw->set_root(c);
        mw->show();
        heap("show");
        Loop::get().after(2500, [heap] { heap("painted"); });
        Loop::get().after(5000, [heap] { trim_caches(); heap("trimmed"); });
        return app::run();
    }
    auto *w = new Window("libdelayui 데모", "org.delayos.delayui-demo", 1000, 680);
    g_win = w;
    w->set_min_size(560, 400);
    if (const char *z = getenv("DELAYUI_DEMO_ZOOM")) w->set_zoom(float(atof(z)));   // content zoom preview
    if (const char *tm = getenv("DELAYUI_DEMO_TRIM_MS")) Loop::get().after(atoi(tm), [] { trim_caches(); fprintf(stderr, "trimmed\n"); });
    auto *rootb = row(0);
    // sidebar
    auto *side = column(2);
    side->fixed_w = 220;
    side->padding(12, 10);
    side->bg = theme::get().sidebar();
    const char *names[] = {"컨트롤", "목록", "격자", "편집기"};
    const char *glyphs[] = {"grid", "list", "image", "file-text"};
    for (int i = 0; i < 4; i++) g_nav.push_back(side->add<NavItem>(names[i], glyphs[i], [i] { show_page(i); }));
    g_nav[1]->badge = "100k";
    side->add<Spacer>(0, 1);
    auto *about = side->add<NavItem>("정보", "info", [] {
        Dialog::open(g_win, "libdelayui 0.3", "DelayOS 네이티브 앱 도구. QML 없이 같은 모양으로 그려요.", {"확인"}, {});
    });
    about->icon_tile = true;   // the Settings sidebar look
    rootb->adopt(side);
    // content
    auto *main = column(8);
    main->padding(16, 24);
    main->stretch = 1;
    g_title = main->add<PageTitle>();
    g_pages = static_cast<Box *>(main->adopt(column(0)));
    g_pages->stretch = 1;
    for (Widget *p : {controls_page(), list_page(), grid_page(), editor_page()}) { p->stretch = 1; g_pages->adopt(p); }
    rootb->adopt(main);
    w->set_root(rootb);
    show_page(0);
    theme::changed.connect([side] { side->bg = theme::get().sidebar(); });
    w->on_key = [](const KeyEvent &e) {
        if (e.ctrl && (e.sym == XKB_KEY_q || e.sym == XKB_KEY_w)) { app::quit(); return true; }
        return false;
    };
    w->on_files_dropped = [](const std::vector<std::string> &u) {
        g_win->toast(std::to_string(u.size()) + "개 놓음: " + portal::uri_to_path(u[0]), "file");
    };
    w->show();
    bool st = false;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--selftest")) st = true;
        else if (!strcmp(argv[i], "--page") && i + 1 < argc) show_page(atoi(argv[++i]));
        else if (!strcmp(argv[i], "--open") && i + 1 < argc) {
            std::string what = argv[++i];
            Loop::get().after(700, [what] {
                if (what == "dialog") click(t_accent);
                else if (what == "menu") { show_page(1); Loop::get().after(200, [] { Rect r = t_list->row_rect(3); g_win->pointer_motion(r.x + 200, r.y + 10); g_win->pointer_button(BTN_RIGHT, true, r.x + 200, r.y + 10); g_win->pointer_button(BTN_RIGHT, false, r.x + 200, r.y + 10); }); }
                else if (what == "dropdown") click(t_drop);
                else if (what == "toast") click(t_basic);
            });
        }
    }
    if (st) { selftest(); Loop::get().after(1500, [] { run_steps(0); }); }
    return app::run();
}
