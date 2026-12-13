// 하는 일: monitor.h 구현. 주 모니터는 KWin 설정(kwinoutputconfig.json)의 우선순위 1번 출력,
//          그게 없으면 맨 위 왼쪽 출력이에요. 설정 파일은 모니터가 바뀔 때만 읽어요.
#include "monitor/monitor.h"
#include "settings/settings.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <string>

namespace ds::monitor {
Signal<> changed;

namespace {
std::string g_primary_name;
bool g_hooked = false, g_read = false;

// kwinoutputconfig.json: the current setup lists outputs by index with "priority"; the "outputs" array
// gives each index its connector name. A small scan instead of a JSON parser: the name of the entry whose
// priority is 1 (KWin writes the file only when the screen setup changes).
void read_kwin_primary() {
    g_read = true;
    g_primary_name.clear();
    std::string path = settings::config_dir() + "/kwinoutputconfig.json";
    FILE *f = fopen(path.c_str(), "re");
    if (!f) return;
    std::string s;
    char buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0 && s.size() < (1u << 20)) s.append(buf, n);
    fclose(f);
    // outputIndex of priority 1 in the last "setups" entry KWin wrote
    size_t setups = s.find("\"setups\"");
    if (setups == std::string::npos) return;
    int index = -1;
    for (size_t p = s.find("\"priority\": 1", setups); p != std::string::npos; p = s.find("\"priority\": 1", p + 1)) {
        if (s[p + 13] >= '0' && s[p + 13] <= '9') continue;   // 10, 11 …
        size_t o = s.rfind("\"outputIndex\":", p);
        if (o != std::string::npos && o > setups) index = atoi(s.c_str() + o + 14);
    }
    if (index < 0) return;
    // the index-th object of "outputs" → its "connectorName"
    size_t outs = s.find("\"outputs\"");
    if (outs == std::string::npos || outs > setups) outs = s.find("\"outputs\"");
    size_t p = outs;
    for (int i = 0; i <= index && p != std::string::npos; i++) p = s.find("\"connectorName\":", p + 1);
    if (p == std::string::npos || p > setups) return;
    size_t a = s.find('"', p + 16);
    size_t b = a == std::string::npos ? a : s.find('"', a + 1);
    if (b != std::string::npos) g_primary_name = s.substr(a + 1, b - a - 1);
}

void hook() {
    if (g_hooked) return;
    g_hooked = true;
    auto &wl = Wl::get();
    wl.on_output_added.push_back([](Output *) { g_read = false; changed.emit(); });
    wl.on_output_removed.push_back([](Output *) { g_read = false; changed.emit(); });
}
} // namespace

Output *primary() {
    hook();
    if (!g_read) read_kwin_primary();
    Output *first = nullptr;
    for (auto *o : Wl::get().outputs) {
        if (!o->done) continue;
        // no KWin priority: the top-left screen (xdg-output logical position, else wl_output geometry)
        auto key = [](const Output *x) { return x->lw ? std::pair(x->ly, x->lx) : std::pair(x->y, x->x); };
        if (!first || key(o) < key(first)) first = o;
        if (!g_primary_name.empty() && o->name == g_primary_name) return o;
    }
    return first;
}
}
