// 하는 일: ime.h 구현 (zwp_text_input_v3 하나를 좌석에 만들어 두고, 들어온 표면에 맞는 입력 칸으로 보내요).
#include "search/ime.h"
#include "core/log.h"
#include "text-input-unstable-v3-client-protocol.h"
#include <string>
#include <vector>

namespace ds::ime {
namespace {
struct Client {
    Surface *s;
    std::function<TextField *()> field;
    std::function<void()> on_input;
    bool suspended = false;
};
std::vector<Client> g_clients;
zwp_text_input_v3 *g_ti;
wl_surface *g_entered;          // surface the text-input entered
bool g_enabled = false;
uint32_t g_commits = 0;         // number of commit requests (done's serial counts them)
// pending state, applied on done
std::string p_preedit, p_commit;
int p_pre_cur = -1;
uint32_t p_del_before = 0, p_del_after = 0;
bool p_has_preedit = false;

Client *client_of(wl_surface *ws) {
    for (auto &c : g_clients) if (c.s->wl() == ws) return &c;
    return nullptr;
}

void send_state(Client &c, TextField *f) {
    // surrounding text: the typed text (without preedit), cursor = anchor = caret (bytes)
    const std::string &t = f->text();
    std::string sur = t.size() > 3000 ? t.substr(0, 3000) : t;
    uint32_t cur = uint32_t(std::min(f->cursor(), sur.size()));
    zwp_text_input_v3_set_surrounding_text(g_ti, sur.c_str(), int32_t(cur), int32_t(cur));
    zwp_text_input_v3_set_content_type(g_ti, ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE, ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_NORMAL);
    Rect r = f->caret_rect();
    zwp_text_input_v3_set_cursor_rectangle(g_ti, int32_t(r.x), int32_t(r.y), int32_t(std::max(1.f, r.w)), int32_t(std::max(1.f, r.h)));
    (void)c;
}

void apply(Client &c) {
    TextField *f = c.field ? c.field() : nullptr;
    if (!f || c.suspended) return;
    if (p_del_before || p_del_after) f->delete_surrounding(p_del_before, p_del_after);
    if (!p_commit.empty()) { f->set_preedit({}, -1); f->insert(p_commit); }
    f->set_preedit(p_has_preedit ? p_preedit : std::string(), p_pre_cur);
    if (c.on_input && (!p_commit.empty() || p_has_preedit)) c.on_input();
}

void enable_for(Client &c) {
    TextField *f = c.field ? c.field() : nullptr;
    if (!f || c.suspended) {
        if (g_enabled) { zwp_text_input_v3_disable(g_ti); zwp_text_input_v3_commit(g_ti); g_commits++; g_enabled = false; }
        return;
    }
    if (!g_enabled) zwp_text_input_v3_enable(g_ti);
    g_enabled = true;
    send_state(c, f);
    zwp_text_input_v3_commit(g_ti);
    g_commits++;
}

void t_enter(void *, zwp_text_input_v3 *, wl_surface *s) {
    g_entered = s;
    if (Client *c = client_of(s)) enable_for(*c);
}
void t_leave(void *, zwp_text_input_v3 *, wl_surface *s) {
    if (g_entered == s) g_entered = nullptr;
    if (g_enabled) { zwp_text_input_v3_disable(g_ti); zwp_text_input_v3_commit(g_ti); g_commits++; g_enabled = false; }
    // a composing syllable is dropped with the focus (as Qt does)
    if (Client *c = client_of(s)) if (TextField *f = c->field ? c->field() : nullptr) f->set_preedit({}, -1);
}
void t_preedit(void *, zwp_text_input_v3 *, const char *text, int32_t begin, int32_t) {
    p_has_preedit = text && *text;
    p_preedit = text ? text : "";
    p_pre_cur = begin;
}
void t_commit(void *, zwp_text_input_v3 *, const char *text) { p_commit = text ? text : ""; }
void t_delete(void *, zwp_text_input_v3 *, uint32_t before, uint32_t after) { p_del_before = before; p_del_after = after; }
void t_done(void *, zwp_text_input_v3 *, uint32_t serial) {
    Client *c = g_entered ? client_of(g_entered) : nullptr;
    bool had = !p_commit.empty() || p_has_preedit || p_del_before || p_del_after;
    if (c && g_enabled) {
        // typed text (commit/preedit) is input like a key: drawn at once, not after the next frame callback
        if (had) perf_mark_input();
        g_input_urgent = had;
        apply(*c);
        g_input_urgent = false;
    }
    p_preedit.clear(); p_commit.clear(); p_has_preedit = false; p_pre_cur = -1; p_del_before = p_del_after = 0;
    // the state we sent is current again only when the compositor saw every commit we made
    if (had && c && g_enabled && serial == g_commits) {
        if (TextField *f = c->field ? c->field() : nullptr) { send_state(*c, f); zwp_text_input_v3_commit(g_ti); g_commits++; }
    }
}
zwp_text_input_v3_listener make_listener() {
    zwp_text_input_v3_listener l{};   // v1 events only (the newer ones are never sent at version 1)
    l.enter = t_enter; l.leave = t_leave; l.preedit_string = t_preedit; l.commit_string = t_commit;
    l.delete_surrounding_text = t_delete; l.done = t_done;
    return l;
}
const zwp_text_input_v3_listener listener = make_listener();

bool ensure() {
    if (g_ti) return true;
    Wl &w = Wl::get();
    if (!w.text_input_mgr || !w.seat) return false;
    g_ti = zwp_text_input_manager_v3_get_text_input(w.text_input_mgr, w.seat);
    zwp_text_input_v3_add_listener(g_ti, &listener, nullptr);
    return true;
}
} // namespace

void attach(Surface *s, std::function<TextField *()> field, std::function<void()> on_input) {
    if (!ensure()) { LOGD("no text-input-v3: IME off"); }
    for (auto &c : g_clients) if (c.s == s) { c.field = std::move(field); c.on_input = std::move(on_input); return; }
    g_clients.push_back({s, std::move(field), std::move(on_input)});
}

void detach(Surface *s) {
    for (size_t i = 0; i < g_clients.size(); i++)
        if (g_clients[i].s == s) {
            if (g_ti && g_entered == s->wl() && g_enabled) {
                zwp_text_input_v3_disable(g_ti); zwp_text_input_v3_commit(g_ti); g_commits++; g_enabled = false;
            }
            g_clients.erase(g_clients.begin() + long(i));
            return;
        }
}

void update(Surface *s) {
    if (!g_ti || !g_entered || g_entered != s->wl()) return;
    if (Client *c = client_of(g_entered)) enable_for(*c);
}

void suspend(Surface *s, bool off) {
    for (auto &c : g_clients)
        if (c.s == s) {
            c.suspended = off;
            if (g_ti && g_entered == s->wl()) enable_for(c);
        }
}
}
