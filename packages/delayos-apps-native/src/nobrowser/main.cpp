// 하는 일: 웹 브라우저가 없을 때 링크를 누르면 뜨는 작은 창이에요 (delay-nobrowser 의 C++ 판). 스토어의 브라우저
//          설치를 안내하고, 링크를 클립보드에 복사해 둬요.
// 부르는 곳: /usr/bin/delay-nobrowser 가 /usr/lib/delayos/delay-nobrowser-native 를 실행해요 (DELAY_APPS_PY=1 이면
//          파이썬 판). org.delayos.NoBrowser.desktop 이 웹 링크의 마지막 처리기예요 (/etc/xdg/mimeapps.list).
// delay-nobrowser [URL]: DelayOS ships no web browser. Until one is installed (first-start wizard or the Store),
// a link opens this window instead of nothing. It offers the browsers of the Delay Store (one click each) and
// copies the link so it can be pasted later. Checklist: notes/apps-cpp-S2-nobrowser.md (NOB-*).
#include "../common/syskit.h"
#include "core/loop.h"
#include "ui/app.h"
#include "ui/controls.h"
#include "ui/window.h"
#include "wl/wl.h"
#include <cstring>
#include <string>
#include <xkbcommon/xkbcommon-keysyms.h>

using namespace ds;
using namespace ds::ui;

namespace {
// NOB-DATA-01: the browsers and their Flatpak ids, in this order (3 per row)
const std::pair<const char *, const char *> kBrowsers[] = {
    {"Google Chrome", "com.google.Chrome"}, {"Firefox", "org.mozilla.firefox"}, {"Microsoft Edge", "com.microsoft.Edge"},
    {"Brave", "com.brave.Browser"}, {"Opera", "com.opera.Opera"}, {"Vivaldi", "com.vivaldi.Vivaldi"}};

// the Store, detached: it stays open when this window closes
void store(std::vector<std::string> args) {
    args.insert(args.begin(), "delay-store");
    sk::detach(args);
}

// a link shown cut at 67 characters + "…" (Python: url[:67] + "…" when len >= 70); counts code points, not bytes
std::string shorten(const std::string &u) {
    size_t cps = 0;
    for (unsigned char ch : u) cps += (ch & 0xC0) != 0x80;
    if (cps < 70) return u;
    size_t i = 0, n = 0;
    for (; i < u.size(); i++) {
        if ((static_cast<unsigned char>(u[i]) & 0xC0) != 0x80 && n++ == 67) break;
    }
    return u.substr(0, i) + "…";
}
}  // namespace

int main(int argc, char **argv) {
    std::string url;
    for (int i = 1; i < argc; i++)
        if (argv[i][0] != '-') { url = argv[i]; break; }
    if (!app::init(argc, argv, nullptr)) return 1;

    auto *w = new Window(sk::tr("웹 브라우저 없음"), "org.delayos.NoBrowser", 460, 300);
    auto *col = column(10);
    col->pad[0] = 20; col->pad[1] = 22; col->pad[2] = 18; col->pad[3] = 22;
    col->add<Label>(sk::tr("웹 브라우저가 설치되어 있지 않습니다"), 15, Weight::SemiBold);
    auto *body = col->add<Label>(sk::tr("링크를 열려면 딜레이스토어에서 브라우저를 하나 설치하세요. 설치한 브라우저가 기본 브라우저가 됩니다."));
    body->wrap = true;
    if (!url.empty()) {
        // plain text always (NOB-FIX-03: a link with "<" is never rich text here)
        auto *u = col->add<Label>(sk::tr("링크를 클립보드에 복사했습니다:") + " " + shorten(url));
        u->wrap = true;
        u->tone = Tone::Secondary;
    }
    auto *grid = column(8);
    col->adopt(grid);
    Box *line = nullptr;
    int i = 0;
    for (auto &[name, id] : kBrowsers) {
        if (i++ % 3 == 0) line = static_cast<Box *>(grid->adopt(row(8)));
        auto *b = line->add<Button>(name);
        b->fixed_w = 1;              // equal columns (QGridLayout): all width comes from the stretch
        b->stretch = 1;
        b->min_h = 34;
        b->clicked = [w, id = std::string(id)] { store({id}); w->close(); };
    }
    auto *bottom = row(8);
    col->adopt(bottom);
    bottom->add<Spacer>();
    bottom->add<Button>(sk::tr("딜레이스토어 열기"))->clicked = [w] { store({"--search", "browser"}); w->close(); };
    auto *close = bottom->add<Button>(sk::tr("닫기"));
    close->clicked = [w] { w->close(); };

    // NOB-FIX-01: Enter right after the window appears only closes it (no browser is installed by accident);
    // a button with the keyboard focus takes Enter/Space itself first.
    w->on_key = [w](const KeyEvent &e) {
        if (!e.pressed) return false;
        if (e.sym == XKB_KEY_Escape || e.sym == XKB_KEY_Return || e.sym == XKB_KEY_KP_Enter) { w->close(); return true; }
        return false;
    };
    w->set_root(col);
    w->set_focus(close);
    w->show();

    // the link goes to the clipboard once the window has the keyboard (a selection needs an input serial).
    // NOB-FIX-02: after the window closes, the process stays (invisible) until another client takes the
    // selection or 30 minutes pass, so the link is still there without a clipboard manager (sway Lite).
    if (!url.empty()) {
        auto &wl = Wl::get();
        auto copy = std::make_shared<std::function<void(int)>>();
        *copy = [url, copy, &wl](int tries) {
            if (wl.last_serial == 0 && tries < 100) {
                Loop::get().after(50, [copy, tries] { (*copy)(tries + 1); });
                return;
            }
            wl.set_clipboard(url);
        };
        (*copy)(0);
#ifdef DS_HAVE_OWNS_CLIPBOARD
        app::quit_on_last_window = false;
        w->on_close = [] {
            if (!Wl::get().owns_clipboard()) { app::quit(); return true; }
            Wl::get().on_clipboard_lost = [] { app::quit(); };
            Loop::get().after(30 * 60 * 1000, [] { app::quit(); });
            return true;
        };
#endif
    }
    return app::run();
}
