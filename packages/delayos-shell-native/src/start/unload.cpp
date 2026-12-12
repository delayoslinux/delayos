// 하는 일: unload.h 구현.
#include "start/unload.h"
#include "core/loop.h"
#include "gfx/text.h"
#include "search/icons.h"
#include "ui/popup.h"
#include <malloc.h>
#include <string>
#include <vector>

namespace ds::unload {
namespace {
struct P { std::string name; int timer; std::function<void()> drop; };
std::vector<P> g;
P *find(std::string_view n) { for (auto &p : g) if (p.name == n) return &p; return nullptr; }
}

void later(std::string_view name, std::function<void()> drop) {
    cancel(name);
    std::string n(name);
    int t = Loop::get().after(20000, [n] {
        P *p = find(n);
        if (!p) return;
        auto drop = std::move(p->drop);
        for (size_t i = 0; i < g.size(); i++) if (g[i].name == n) { g.erase(g.begin() + long(i)); break; }
        Popup *pp = popups::get(n, false);
        if (!pp || pp->visible()) return;
        if (drop) drop();
        pp->release_buffers();
        // nothing of S2 is open any more: its line-glyph masks go too
        bool any = false;
        for (const char *o : {"start", "commandbar", "winx", "clipboard", "emoji", "allapps"})
            if (Popup *q = popups::get(o, false)) any |= q->visible();
        if (!any) kit::icon_trim();
        malloc_trim(0);
    });
    g.push_back({n, t, std::move(drop)});
}

void cancel(std::string_view name) {
    for (size_t i = 0; i < g.size(); i++)
        if (g[i].name == name) { Loop::get().cancel(g[i].timer); g.erase(g.begin() + long(i)); return; }
}
}
