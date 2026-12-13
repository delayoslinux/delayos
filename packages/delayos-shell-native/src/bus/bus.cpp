// 하는 일: bus.h 구현.
#include "bus/bus.h"
#include "core/log.h"
#include "core/loop.h"
#include "ui/popup.h"
#include <cstring>
#include <string>
#include <vector>

namespace ds::bus {
namespace {
std::vector<std::pair<std::string, std::function<void(std::string_view)>>> g_query;

int on_shell_signal(sd_bus_message *m, void *, sd_bus_error *) {
    perf_mark_input();
    const char *member = sd_bus_message_get_member(m);
    const char *a = nullptr, *b = nullptr;
    if (!strcmp(member, "Query")) {
        if (sd_bus_message_read(m, "ss", &a, &b) < 0) return 0;
        for (auto &q : g_query) if (q.first == a) { q.second(b); return 0; }
        popups::query(a, b);
        return 0;
    }
    if (sd_bus_message_read(m, "s", &a) < 0) return 0;
    if (!strcmp(member, "Toggle")) popups::toggle(a);
    else if (!strcmp(member, "Show")) popups::show(a);
    else if (!strcmp(member, "Hide")) popups::hide(a);
    return 0;
}
} // namespace

bool init() {
    sd_bus *b = session();
    if (!b) { LOGE("no session bus"); return false; }
    // only the delay-shell command (which owns org.delayos.Shell for a moment) may drive popups
    sd_bus_match_signal(b, nullptr, "org.delayos.Shell", "/org/delayos/Shell", "org.delayos.Shell", nullptr,
                        on_shell_signal, nullptr);
    return true;
}

void on_query(const char *name, std::function<void(std::string_view)> fn) { g_query.push_back({name, std::move(fn)}); }
}
